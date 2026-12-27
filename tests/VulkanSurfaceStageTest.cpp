// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: VulkanSurfaceStageTest.cpp
What the Vulkan raster passes take from a surface's material stages
(src/renderer/VulkanSurfaceStage.h), on synthetic stages:
- #508: the light, ambient and fog passes draw a surface with the stage the base
  pass drew.  They took the first stage with a texture, whatever its condition
  register said, so a material with a glow stage and a material-wide diffusemap
  (which becomes its last stage) was lit with the glow's texture.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "VulkanSurfaceStage.h"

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

// Stand-ins: the stage choice only compares these pointers, or hands them to the
// context's callbacks, and never looks into them.
static char bindingStorage[ 8 ];
static char imageStorage[ 16 ];
static char megaTextureStorage[ 2 ];

static const sdDeclRenderBinding* Binding( int index ) {
	return reinterpret_cast< const sdDeclRenderBinding* >( &bindingStorage[ index ] );
}

static idImage* Image( int index ) {
	return reinterpret_cast< idImage* >( &imageStorage[ index ] );
}

static idMegaTexture* MegaTexture( int index ) {
	return reinterpret_cast< idMegaTexture* >( &megaTextureStorage[ index ] );
}

static const sdDeclRenderBinding* const DIFFUSE_MAP = Binding( 0 );
static const sdDeclRenderBinding* const BUMP_MAP = Binding( 1 );
static const sdDeclRenderBinding* const SPECULAR_MAP = Binding( 2 );
static const sdDeclRenderBinding* const MAP = Binding( 3 );
static const sdDeclRenderBinding* const CINEMATIC_Y = Binding( 4 );

static idImage* const WHITE = Image( 0 );
static idImage* const BLACK = Image( 1 );
static idImage* const GREY = Image( 2 );
static idImage* const DEFAULTED = Image( 3 );	// a missing file's default image
static idImage* const GLOW = Image( 4 );
static idImage* const DIFFUSE = Image( 5 );
static idImage* const BUMP = Image( 6 );
static idImage* const SPECULAR = Image( 7 );
static idImage* const OTHER_DIFFUSE = Image( 8 );
static idImage* const LEVEL = Image( 9 );		// a MegaTexture's coarsest level

static bool ImageUsable( const idImage* image ) {
	return image != NULL && image != DEFAULTED;
}

// MegaTexture( 0 ) has its coarsest level loaded; MegaTexture( 1 ) has none yet
static idImage* MegaTextureImage( idMegaTexture* megaTexture ) {
	return megaTexture == MegaTexture( 0 ) ? LEVEL : NULL;
}

static vulkanStageChoiceContext_t Context() {
	vulkanStageChoiceContext_t context;
	std::memset( &context, 0, sizeof( context ) );
	context.diffuseMap = DIFFUSE_MAP;
	context.map = MAP;
	context.cinematicY = CINEMATIC_Y;
	context.placeholders[ 0 ] = WHITE;
	context.placeholders[ 1 ] = BLACK;
	context.placeholders[ 2 ] = GREY;
	context.imageUsable = ImageUsable;
	context.megaTextureImage = MegaTextureImage;
	return context;
}

// registers[ ON ] is 1 and registers[ OFF ] is 0, as a stage's condition evaluates
static const int ON = 0;
static const int OFF = 1;
static const float registers[ 2 ] = { 1.0f, 0.0f };

struct testStage_t {
	materialStage_t		stage;
	stageTexture_t		textures[ 3 ];
};

static void InitStage( testStage_t& test, int condition ) {
	std::memset( &test, 0, sizeof( test ) );
	test.stage.conditionRegister = condition;
	test.stage.drawStateBits = 0x65;	// source alpha over
	test.stage.textures = test.textures;
}

static void AddTexture( testStage_t& test, const sdDeclRenderBinding* binding, idImage* image ) {
	test.textures[ test.stage.numTextures ].renderBinding = binding;
	test.textures[ test.stage.numTextures ].image = image;
	test.stage.numTextures++;
}

// An interaction stage, as idMaterial::CompleteInterationStage leaves one: the
// diffuse, bump and specular maps
static void InitInteractionStage( testStage_t& test, int condition, idImage* diffuse ) {
	InitStage( test, condition );
	test.stage.drawStateBits = 0;
	AddTexture( test, DIFFUSE_MAP, diffuse );
	AddTexture( test, BUMP_MAP, BUMP );
	AddTexture( test, SPECULAR_MAP, SPECULAR );
}

// The stages a material keeps, in its order (idMaterial::GetStage indexes one array)
static materialStage_t stages[ 4 ];

static void Arrange( const testStage_t* tests, int count ) {
	for ( int index = 0; index < count; ++index ) {
		stages[ index ] = tests[ index ].stage;
	}
}

// Both passes draw the surface with stage expectedStage (-1: none) and image
// expectedImage: the base pass, and the light, ambient and fog passes.
static void ExpectStage( int numStages, int expectedStage, const idImage* expectedImage, const char* what ) {
	const vulkanStageChoiceContext_t context = Context();
	const materialStage_t* expected = expectedStage >= 0 ? &stages[ expectedStage ] : NULL;
	const vulkanStageChoice_t base = VulkanBaseStage( stages, numStages, registers, context );
	const vulkanStageChoice_t interaction = VulkanInteractionStage( stages, numStages, registers, context );
	Expect( base.stage == expected && base.image == expectedImage, va( "%s: the base pass's stage", what ) );
	if ( interaction.stage != expected || interaction.image != expectedImage ) {
		std::printf( "  the interaction took stage %d, image %d; expected stage %d, image %d\n",
			interaction.stage != NULL ? static_cast< int >( interaction.stage - stages ) : -1,
			interaction.image != NULL ? static_cast< int >( reinterpret_cast< const char* >( interaction.image ) - imageStorage ) : -1,
			expectedStage,
			expectedImage != NULL ? static_cast< int >( reinterpret_cast< const char* >( expectedImage ) - imageStorage ) : -1 );
	}
	Expect( interaction.stage == expected && interaction.image == expectedImage,
		va( "%s: the light, ambient and fog passes draw the base pass's stage", what ) );
}

static void TestStageChoice() {
	testStage_t tests[ 4 ];

	// volcano/reactor's shape: a glow stage, then the material-wide diffusemap that
	// idMaterial::ParseMaterial makes the last stage
	InitStage( tests[ 0 ], ON );
	tests[ 0 ].stage.drawStateBits = 0x22;	// blend add
	AddTexture( tests[ 0 ], MAP, GLOW );
	InitInteractionStage( tests[ 1 ], ON, DIFFUSE );
	Arrange( tests, 2 );
	ExpectStage( 2, 1, DIFFUSE, "a glow stage before the material's diffusemap" );

	// a stage whose condition is off draws nothing, in any pass
	InitInteractionStage( tests[ 0 ], OFF, OTHER_DIFFUSE );
	InitInteractionStage( tests[ 1 ], ON, DIFFUSE );
	Arrange( tests, 2 );
	ExpectStage( 2, 1, DIFFUSE, "a switched-off stage first" );

	// nor does a stage blended zero, one
	InitInteractionStage( tests[ 0 ], ON, OTHER_DIFFUSE );
	tests[ 0 ].stage.drawStateBits = 0x21;
	InitInteractionStage( tests[ 1 ], ON, DIFFUSE );
	Arrange( tests, 2 );
	ExpectStage( 2, 1, DIFFUSE, "a stage blended zero, one first" );

	// every stage switched off: the base pass draws nothing, and nothing is lit
	InitInteractionStage( tests[ 0 ], OFF, DIFFUSE );
	Arrange( tests, 1 );
	ExpectStage( 1, -1, NULL, "every stage switched off" );

	// one interaction stage: it, whatever the order of its textures
	InitStage( tests[ 0 ], ON );
	tests[ 0 ].stage.drawStateBits = 0;
	AddTexture( tests[ 0 ], BUMP_MAP, BUMP );
	AddTexture( tests[ 0 ], DIFFUSE_MAP, DIFFUSE );
	Arrange( tests, 1 );
	ExpectStage( 1, 0, DIFFUSE, "one stage, its bump map first" );

	// a placeholder diffuse map ranks below a real map
	InitInteractionStage( tests[ 0 ], ON, WHITE );
	InitStage( tests[ 1 ], ON );
	AddTexture( tests[ 1 ], MAP, GLOW );
	Arrange( tests, 2 );
	ExpectStage( 2, 1, GLOW, "a white diffuse map, then a map" );

	// a missing file's default image is never drawn
	InitInteractionStage( tests[ 0 ], ON, DEFAULTED );
	tests[ 0 ].stage.numTextures = 1;
	InitStage( tests[ 1 ], ON );
	AddTexture( tests[ 1 ], CINEMATIC_Y, OTHER_DIFFUSE );
	Arrange( tests, 2 );
	ExpectStage( 2, 1, OTHER_DIFFUSE, "a defaulted diffuse map, then a cinematic" );

	// equal textures: the first stage's
	InitInteractionStage( tests[ 0 ], ON, DIFFUSE );
	InitInteractionStage( tests[ 1 ], ON, OTHER_DIFFUSE );
	Arrange( tests, 2 );
	ExpectStage( 2, 0, DIFFUSE, "two interaction stages" );

	// a MegaTexture stage with a level loaded wins over textures; one without a level
	// yet is passed over
	InitInteractionStage( tests[ 0 ], ON, OTHER_DIFFUSE );
	InitStage( tests[ 1 ], ON );
	tests[ 1 ].stage.megaTexture = MegaTexture( 0 );
	InitInteractionStage( tests[ 2 ], ON, DIFFUSE );
	Arrange( tests, 3 );
	ExpectStage( 3, 1, LEVEL, "a MegaTexture stage between interaction stages" );
	const vulkanStageChoice_t mega = VulkanBaseStage( stages, 3, registers, Context() );
	Expect( mega.megaTexture == MegaTexture( 0 ), "the MegaTexture stage's choice names its MegaTexture" );
	InitStage( tests[ 0 ], ON );
	tests[ 0 ].stage.megaTexture = MegaTexture( 1 );
	InitInteractionStage( tests[ 1 ], ON, DIFFUSE );
	Arrange( tests, 2 );
	const vulkanStageChoice_t unloaded = VulkanBaseStage( stages, 2, registers, Context() );
	Expect( unloaded.stage == &stages[ 1 ] && unloaded.image == DIFFUSE && unloaded.megaTexture == NULL,
		"a MegaTexture with no level loaded yet: the next stage" );

	// no registers (a surface whose material wasn't evaluated): no stage
	const vulkanStageChoice_t none = VulkanBaseStage( stages, 2, NULL, Context() );
	Expect( none.stage == NULL && none.image == NULL, "no registers: no stage" );
}

int main() {
	TestStageChoice();

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: the Vulkan raster passes draw each surface with the stage the base pass drew\n" );
	return 0;
}
