// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: VulkanInteractionVariantTest.cpp
Which lit interaction a device's push constants allow
(src/renderer/VulkanInteractionVariant.h, #535):
- Since #510 (PR #531) the lit pipelines took 224 bytes of push constants, the
  light block and the bump and specular maps' texture matrices, and a device with
  160 to 223 bytes, lit before, drew the albedo pass: no lit interaction, ambient
  pass, fog or skinned lighting.  Such a device now draws the 40-float variant,
  which moves the bump and specular maps by the diffuse map's matrix, as before
  #510; one with 224 bytes keeps each map's own matrix, and one below 160 the
  albedo pass.
- r_vkMaxPushConstantBytes lowers the range used, never raises it.
- VulkanInteractionPushFloats, what an interaction draw pushes, is never more
  than the range the variant came from.
- The variant's define goes after the shader's #version line, with a #line
  directive that keeps the compiler's line numbers those of the file; a byte
  order mark, white space and comments may come before it.  Given shader paths
  (meson passes interaction.vert and skinned_interaction.vert), it checks each
  file's defined text too.
With --print-defined <0|1> <path> it prints a shader as CreateInteractionPipeline
compiles it for that variant: tests/test_vulkan_interaction_push_layout.py uses it
to check that the shaders, with each define, declare the push block these sizes
assume.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "VulkanInteractionVariant.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#if defined( _WIN32 )
#include <fcntl.h>
#include <io.h>
#endif

// Globals idLib refers to; nothing here calls through them
idCommon * common = NULL;
idSys * sys = NULL;
idDeclManager * declManager = NULL;
idCVar * idCVar::staticVars = NULL;
idCVarSystem * cvarSystem = NULL;
idFileSystem * fileSystem = NULL;

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

static const char* VariantName( vulkanInteractionVariant_t variant ) {
	switch ( variant ) {
		case VULKAN_INTERACTION_LIT_PER_MAP: return "lit, per-map matrices";
		case VULKAN_INTERACTION_LIT_40: return "lit, 40 floats";
		default: return "albedo";
	}
}

static void ExpectTier( unsigned int deviceBytes, int capBytes, int floats, vulkanInteractionVariant_t variant ) {
	const int gotFloats = VulkanPushConstantFloats( deviceBytes, capBytes );
	const vulkanInteractionVariant_t gotVariant = VulkanInteractionVariant( gotFloats );
	if ( gotFloats != floats || gotVariant != variant ) {
		std::printf( "FAIL: a device with %u bytes of push constants, r_vkMaxPushConstantBytes %d: "
			"%d floats, %s (expected %d floats, %s)\n", deviceBytes, capBytes, gotFloats,
			VariantName( gotVariant ), floats, VariantName( variant ) );
		failures++;
	}
}

static void TestVariants() {
	// every size a device can report, from the 128 bytes Vulkan promises up
	for ( unsigned int bytes = 128; bytes < 160; ++bytes ) {
		ExpectTier( bytes, 0, VULKAN_BASE_PUSH_FLOATS, VULKAN_INTERACTION_ALBEDO );
	}
	for ( unsigned int bytes = 160; bytes < 224; ++bytes ) {
		ExpectTier( bytes, 0, VULKAN_LIGHT_BLOCK_PUSH_FLOATS, VULKAN_INTERACTION_LIT_40 );
	}
	for ( unsigned int bytes = 224; bytes <= 4096; ++bytes ) {
		ExpectTier( bytes, 0, VULKAN_INTERACTION_PUSH_FLOATS, VULKAN_INTERACTION_LIT_PER_MAP );
	}
	Expect( VULKAN_BASE_PUSH_FLOATS * sizeof( float ) == 128 && VULKAN_LIGHT_BLOCK_PUSH_FLOATS * sizeof( float ) == 160 &&
		VULKAN_INTERACTION_PUSH_FLOATS * sizeof( float ) == 224, "the tiers are 128, 160 and 224 bytes" );

	// r_vkMaxPushConstantBytes: 0 or less leaves the device's maximum; a cap lowers it,
	// never below the 128 bytes every device has, and never raises it
	ExpectTier( 256, 0, VULKAN_INTERACTION_PUSH_FLOATS, VULKAN_INTERACTION_LIT_PER_MAP );
	ExpectTier( 256, -1, VULKAN_INTERACTION_PUSH_FLOATS, VULKAN_INTERACTION_LIT_PER_MAP );
	ExpectTier( 256, 224, VULKAN_INTERACTION_PUSH_FLOATS, VULKAN_INTERACTION_LIT_PER_MAP );
	ExpectTier( 256, 223, VULKAN_LIGHT_BLOCK_PUSH_FLOATS, VULKAN_INTERACTION_LIT_40 );
	ExpectTier( 256, 160, VULKAN_LIGHT_BLOCK_PUSH_FLOATS, VULKAN_INTERACTION_LIT_40 );
	ExpectTier( 256, 159, VULKAN_BASE_PUSH_FLOATS, VULKAN_INTERACTION_ALBEDO );
	ExpectTier( 256, 128, VULKAN_BASE_PUSH_FLOATS, VULKAN_INTERACTION_ALBEDO );
	ExpectTier( 256, 4, VULKAN_BASE_PUSH_FLOATS, VULKAN_INTERACTION_ALBEDO );
	ExpectTier( 160, 256, VULKAN_LIGHT_BLOCK_PUSH_FLOATS, VULKAN_INTERACTION_LIT_40 );
	ExpectTier( 128, 4096, VULKAN_BASE_PUSH_FLOATS, VULKAN_INTERACTION_ALBEDO );

	// a draw pushes what its vertex shader declares, inside the layout's range
	Expect( VulkanInteractionPushFloats( VULKAN_INTERACTION_LIT_PER_MAP ) == 56, "the per-map variant pushes 56 floats" );
	Expect( VulkanInteractionPushFloats( VULKAN_INTERACTION_LIT_40 ) == 40, "the 40-float variant pushes 40 floats" );
	Expect( VulkanInteractionPushFloats( VULKAN_INTERACTION_ALBEDO ) == 32, "the albedo pass pushes 32 floats" );
	for ( unsigned int bytes = 128; bytes <= 512; ++bytes ) {
		const int floats = VulkanPushConstantFloats( bytes, 0 );
		if ( VulkanInteractionPushFloats( VulkanInteractionVariant( floats ) ) > floats ) {
			std::printf( "FAIL: a device with %u bytes: VulkanInteractionPushFloats is more than the range's %d floats\n",
				bytes, floats );
			failures++;
		}
	}

	Expect( idStr::Cmp( VulkanInteractionShaderDefine( VULKAN_INTERACTION_LIT_PER_MAP ),
		"#define OPENETQW_INTERACTION_PER_MAP_MATRICES 1\n" ) == 0, "the per-map variant defines the matrices on" );
	Expect( idStr::Cmp( VulkanInteractionShaderDefine( VULKAN_INTERACTION_LIT_40 ),
		"#define OPENETQW_INTERACTION_PER_MAP_MATRICES 0\n" ) == 0, "the 40-float variant defines them off" );
}

static void ExpectSource( const char* source, const char* expected, const char* what ) {
	const idStr text = VulkanShaderSourceWithDefines( source, idStr::Length( source ), "#define A 1\n" );
	if ( idStr::Cmp( text.c_str(), expected ) != 0 ) {
		std::printf( "FAIL: %s:\n--- got\n%s--- expected\n%s---\n", what, text.c_str(), expected );
		failures++;
	}
}

static void TestDefines() {
	ExpectSource( "#version 450\nvoid main() {}\n",
		"#version 450\n#define A 1\n#line 2\nvoid main() {}\n", "after a first-line #version" );
	ExpectSource( "// a comment\n\n  #  version 450 core\r\nvoid main() {}\n",
		"// a comment\n\n  #  version 450 core\r\n#define A 1\n#line 4\nvoid main() {}\n",
		"after a #version line with comments before it, spaces in it and a CR LF" );
	ExpectSource( "// #version 100\n#version 450\nvoid main() {}\n",
		"// #version 100\n#version 450\n#define A 1\n#line 3\nvoid main() {}\n", "not after a line comment that names #version" );
	ExpectSource( "/* the shader\n#version 100\n*/\n#version 450\nvoid main() {}\n",
		"/* the shader\n#version 100\n*/\n#version 450\n#define A 1\n#line 5\nvoid main() {}\n",
		"not after a #version inside a block comment" );
	ExpectSource( "/* one */ #version 450 /* runs on\nto here */\nvoid main() {}\n",
		"/* one */ #version 450 /* runs on\nto here */\n#define A 1\n#line 3\nvoid main() {}\n",
		"after the block comment a #version line opens, not inside it" );
	ExpectSource( "\xEF\xBB\xBF#version 450\nvoid main() {}\n",
		"\xEF\xBB\xBF#version 450\n#define A 1\n#line 2\nvoid main() {}\n", "after a #version behind a UTF-8 byte order mark" );
	ExpectSource( "\xEF\xBB\xBFvoid main() {}\n",
		"\xEF\xBB\xBF#define A 1\n#line 1\nvoid main() {}\n", "after the byte order mark of a source without #version" );
	ExpectSource( "#version 450",
		"#version 450\n#define A 1\n#line 2\n", "after a #version line the source ends on" );
	ExpectSource( "// a\r#version 450\rvoid main() {}\r",
		"// a\r#version 450\r#define A 1\n#line 3\nvoid main() {}\r", "after a #version line that ends at a lone CR" );
	ExpectSource( "/* a\r\nb */\r\n#version 450\r\nvoid main() {}\r\n",
		"/* a\r\nb */\r\n#version 450\r\n#define A 1\n#line 4\nvoid main() {}\r\n",
		"after a #version line, CR LF counted as one line end, in a block comment too" );
	ExpectSource( "#version 450 // a \\\nb\nvoid main() {}\n",
		"#version 450 // a \\\nb\n#define A 1\n#line 3\nvoid main() {}\n",
		"after the line a backslash joins onto the #version line's comment, not inside the comment" );
	ExpectSource( "#version 450 \\\r\ncore\nvoid main() {}\n",
		"#version 450 \\\r\ncore\n#define A 1\n#line 3\nvoid main() {}\n",
		"after the line a backslash joins onto the #version line" );
	ExpectSource( "// a \\\n#version 100\n#version 450\nvoid main() {}\n",
		"// a \\\n#version 100\n#version 450\n#define A 1\n#line 4\nvoid main() {}\n",
		"not after a #version a backslash joins onto a line comment" );
	ExpectSource( "#version 450\r",
		"#version 450\r#define A 1\n#line 2\n", "after a #version line the source ends on with a CR" );
	ExpectSource( "void main() {}\n",
		"#define A 1\n#line 1\nvoid main() {}\n", "at the start of a source without #version" );
	ExpectSource( "#versionx\n#version 450\n",
		"#define A 1\n#line 1\n#versionx\n#version 450\n", "not after #versionx, and no later #version counts" );
}

static bool ReadFile( const char* path, idStr& text ) {
	FILE* file = std::fopen( path, "rb" );
	if ( file == NULL ) {
		return false;
	}
	char buffer[ 4097 ];
	size_t count;
	while ( ( count = std::fread( buffer, 1, sizeof( buffer ) - 1, file ) ) > 0 ) {
		buffer[ count ] = '\0';	// idStr::Append( text, l ) reads text[ l ] before it checks l
		text.Append( buffer, static_cast< int >( count ) );
	}
	std::fclose( file );
	return true;
}

// A real shader, as CreateInteractionPipeline compiles it: its first line is the
// #version line, so each variant's define and "#line 2" follow it, then the rest of
// the file unchanged
static void TestShaderFile( const char* path ) {
	idStr source;
	if ( !ReadFile( path, source ) ) {
		std::printf( "FAIL: could not read %s\n", path );
		failures++;
		return;
	}
	const int firstLineEnd = source.Find( '\n' );
	if ( firstLineEnd < 0 || idStr::Cmpn( source.c_str(), "#version ", 9 ) != 0 ) {
		std::printf( "FAIL: %s does not start with a #version line\n", path );
		failures++;
		return;
	}
	const vulkanInteractionVariant_t variants[ 2 ] = { VULKAN_INTERACTION_LIT_PER_MAP, VULKAN_INTERACTION_LIT_40 };
	for ( int i = 0; i < 2; ++i ) {
		const char* define = VulkanInteractionShaderDefine( variants[ i ] );
		const idStr text = VulkanShaderSourceWithDefines( source.c_str(), source.Length(), define );
		idStr expected( source.c_str(), 0, firstLineEnd + 1 );
		expected += define;
		expected += "#line 2\n";
		expected += source.c_str() + firstLineEnd + 1;
		const char* name = variants[ i ] == VULKAN_INTERACTION_LIT_PER_MAP ? "per-map" : "40-float";
		if ( text != expected ) {
			std::printf( "FAIL: %s, the %s variant: not its #version line, the define, #line 2 and the rest "
				"of the file\n", path, name );
			failures++;
		} else {
			std::printf( "%s, the %s variant: the define after its #version line, then #line 2\n", path, name );
		}
	}
}

int main( int argc, char** argv ) {
	idStr::InitMemory();	// as idLib::Init: an idStr past its base buffer allocates from it
	if ( argc == 4 && idStr::Cmp( argv[ 1 ], "--print-defined" ) == 0 ) {
		// tests/test_vulkan_interaction_push_layout.py: the shader as the engine
		// compiles it for a variant, 1 per-map or 0 the 40-float one
		idStr source;
		if ( !ReadFile( argv[ 3 ], source ) ) {
			std::fprintf( stderr, "could not read %s\n", argv[ 3 ] );
			return 1;
		}
		const vulkanInteractionVariant_t variant = atoi( argv[ 2 ] ) != 0 ? VULKAN_INTERACTION_LIT_PER_MAP :
			VULKAN_INTERACTION_LIT_40;
		const idStr text = VulkanShaderSourceWithDefines( source.c_str(), source.Length(),
			VulkanInteractionShaderDefine( variant ) );
#if defined( _WIN32 )
		_setmode( _fileno( stdout ), _O_BINARY );	// the text as it is, LF or CR LF
#endif
		std::fwrite( text.c_str(), 1, text.Length(), stdout );
		return 0;
	}
	TestVariants();
	TestDefines();
	for ( int i = 1; i < argc; ++i ) {
		TestShaderFile( argv[ i ] );
	}

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: 160-223 bytes of push constants select the lit interaction's 40-float variant, "
		"224 bytes or more the per-map one, less the albedo pass; VulkanInteractionPushFloats stays within "
		"the range it was given; the variant's define goes after the #version line\n" );
	return 0;
}
