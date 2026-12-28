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
- An interaction draw pushes no more floats than the pipeline layout's range.
- The variant's define goes after the shader's #version line, with a #line
  directive that keeps the compiler's line numbers those of the file.
tests/test_vulkan_interaction_push_layout.py checks that the shaders compiled
with each define declare the push block these sizes assume.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "VulkanInteractionVariant.h"

#include <cstdio>
#include <cstring>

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
			std::printf( "FAIL: a device with %u bytes: an interaction draw pushes past the layout's %d floats\n",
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
		"// #version 100\n#version 450\n#define A 1\n#line 3\nvoid main() {}\n", "not after a comment that names #version" );
	ExpectSource( "#version 450",
		"#version 450\n#define A 1\n#line 2\n", "after a #version line the source ends on" );
	ExpectSource( "void main() {}\n",
		"#define A 1\n#line 1\nvoid main() {}\n", "at the start of a source without #version" );
}

int main() {
	idStr::InitMemory();	// as idLib::Init: an idStr past its base buffer allocates from it
	TestVariants();
	TestDefines();

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: a device with 160-223 bytes of push constants draws the lit interaction's 40-float variant, "
		"224 bytes or more each map's own matrix, less the albedo pass; no draw pushes past the layout\n" );
	return 0;
}
