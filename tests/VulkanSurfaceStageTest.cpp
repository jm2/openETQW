// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: VulkanSurfaceStageTest.cpp
What the Vulkan raster passes take from a surface's material stages
(src/renderer/VulkanSurfaceStage.h), on synthetic stages:
- #508: the light, ambient and fog passes draw a surface with the stage the base
  pass drew.  They took the first stage with a texture, whatever its condition
  register said, so a material with a glow stage and a material-wide diffusemap
  (which becomes its last stage) was lit with the glow's texture.  Where OpenGL's
  interaction pass would not draw the base pass's stage (RB_ARB2_UseStage), they
  take the first stage it would draw, so a stage the base pass skips (one blended
  zero, one) is still lit.
- #510: the bump and specular maps take texture matrices of their own, as
  idMaterial::SetRenderBindings sets them for the OpenGL interaction.  Since
  #500 all three took the diffuse map's, so a bare scale or scroll (which is the
  diffuse map's alone) moved the bump and specular maps too.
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
static char bindingStorage[ 16 ];
static char imageStorage[ 16 ];
static char megaTextureStorage[ 2 ];
static char programStorage[ 2 ];

static const sdDeclRenderBinding* Binding( int index ) {
	return reinterpret_cast< const sdDeclRenderBinding* >( &bindingStorage[ index ] );
}

static idImage* Image( int index ) {
	return reinterpret_cast< idImage* >( &imageStorage[ index ] );
}

static idMegaTexture* MegaTexture( int index ) {
	return reinterpret_cast< idMegaTexture* >( &megaTextureStorage[ index ] );
}

static const sdDeclRenderProgram* Program( int index ) {
	return reinterpret_cast< const sdDeclRenderProgram* >( &programStorage[ index ] );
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

static const sdDeclRenderProgram* const INTERACTION = Program( 0 );	// an interaction program
static const sdDeclRenderProgram* const UNLIT = Program( 1 );		// any other program

static bool ImageUsable( const idImage* image ) {
	return image != NULL && image != DEFAULTED;
}

// MegaTexture( 0 ) has its coarsest level loaded; MegaTexture( 1 ) has none yet
static idImage* MegaTextureImage( idMegaTexture* megaTexture ) {
	return megaTexture == MegaTexture( 0 ) ? LEVEL : NULL;
}

static bool ProgramIsInteraction( const sdDeclRenderProgram* program ) {
	return program == INTERACTION;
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
	context.programIsInteraction = ProgramIsInteraction;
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

// An interaction stage, as idMaterial::CompleteInterationStage leaves one: an
// interaction program, and the diffuse, bump and specular maps
static void InitInteractionStage( testStage_t& test, int condition, idImage* diffuse ) {
	InitStage( test, condition );
	test.stage.drawStateBits = 0;
	test.stage.renderProgram = INTERACTION;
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

// The base pass draws the surface with stage baseStage (-1: none) and image
// baseImage, and the light, ambient and fog passes with interactionStage and
// interactionImage.
static void ExpectStages( int numStages, int baseStage, const idImage* baseImage,
	int interactionStage, const idImage* interactionImage, const char* what ) {
	const vulkanStageChoiceContext_t context = Context();
	const materialStage_t* expectedBase = baseStage >= 0 ? &stages[ baseStage ] : NULL;
	const materialStage_t* expected = interactionStage >= 0 ? &stages[ interactionStage ] : NULL;
	const vulkanStageChoice_t base = VulkanBaseStage( stages, numStages, registers, context );
	const vulkanStageChoice_t interaction = VulkanInteractionStage( stages, numStages, registers, context );
	Expect( base.stage == expectedBase && base.image == baseImage, va( "%s: the base pass's stage", what ) );
	if ( interaction.stage != expected || interaction.image != interactionImage ) {
		std::printf( "  the interaction took stage %d, image %d; expected stage %d, image %d\n",
			interaction.stage != NULL ? static_cast< int >( interaction.stage - stages ) : -1,
			interaction.image != NULL ? static_cast< int >( reinterpret_cast< const char* >( interaction.image ) - imageStorage ) : -1,
			interactionStage,
			interactionImage != NULL ? static_cast< int >( reinterpret_cast< const char* >( interactionImage ) - imageStorage ) : -1 );
	}
	Expect( interaction.stage == expected && interaction.image == interactionImage,
		va( "%s: the light, ambient and fog passes' stage", what ) );
}

// Both passes draw the surface with stage expectedStage (-1: none) and image
// expectedImage: the base pass's stage is one OpenGL's interaction pass draws.
static void ExpectStage( int numStages, int expectedStage, const idImage* expectedImage, const char* what ) {
	ExpectStages( numStages, expectedStage, expectedImage, expectedStage, expectedImage, what );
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
	tests[ 0 ].stage.renderProgram = INTERACTION;
	AddTexture( tests[ 0 ], BUMP_MAP, BUMP );
	AddTexture( tests[ 0 ], DIFFUSE_MAP, DIFFUSE );
	Arrange( tests, 1 );
	ExpectStage( 1, 0, DIFFUSE, "one stage, its bump map first" );

	// a placeholder diffuse map ranks below a real map in the base pass; OpenGL's
	// interaction pass draws the interaction stage, white diffuse map and all, and
	// not the map's stage, which has no interaction program
	InitInteractionStage( tests[ 0 ], ON, WHITE );
	InitStage( tests[ 1 ], ON );
	AddTexture( tests[ 1 ], MAP, GLOW );
	Arrange( tests, 2 );
	ExpectStages( 2, 1, GLOW, 0, WHITE, "a white diffuse map, then a map" );

	// a missing file's default image is never drawn: the base pass draws the
	// cinematic; the interaction lights the interaction stage, with no image of its
	// own (DrawVulkanLightInteraction then takes the white image)
	InitInteractionStage( tests[ 0 ], ON, DEFAULTED );
	tests[ 0 ].stage.numTextures = 1;
	InitStage( tests[ 1 ], ON );
	AddTexture( tests[ 1 ], CINEMATIC_Y, OTHER_DIFFUSE );
	Arrange( tests, 2 );
	ExpectStages( 2, 1, OTHER_DIFFUSE, 0, NULL, "a defaulted diffuse map, then a cinematic" );

	// equal textures: the first stage's
	InitInteractionStage( tests[ 0 ], ON, DIFFUSE );
	InitInteractionStage( tests[ 1 ], ON, OTHER_DIFFUSE );
	Arrange( tests, 2 );
	ExpectStage( 2, 0, DIFFUSE, "two interaction stages" );

	// a MegaTexture stage with a level loaded wins over textures; one without a level
	// yet is passed over.  A MegaTexture stage is an interaction stage
	// (idMaterial::CompleteInterationStage).
	InitInteractionStage( tests[ 0 ], ON, OTHER_DIFFUSE );
	InitStage( tests[ 1 ], ON );
	tests[ 1 ].stage.renderProgram = INTERACTION;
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
	const vulkanStageChoice_t noneLit = VulkanInteractionStage( stages, 2, NULL, Context() );
	Expect( noneLit.stage == NULL && noneLit.image == NULL, "no registers: no stage lit" );
}

// Where OpenGL's interaction pass (RB_ARB2_UseStage, RBP_INTERACTION) would not
// draw the base pass's stage, the light, ambient and fog passes take the first
// stage it would draw: one whose condition is on, that is not a depth stage, and
// whose program is an interaction program.
static void TestInteractionFilter() {
	testStage_t tests[ 4 ];

	// an interaction stage blended zero, one: the base pass skips it and draws
	// nothing, and OpenGL's interaction pass lights it (it sets its own blend)
	InitInteractionStage( tests[ 0 ], ON, DIFFUSE );
	tests[ 0 ].stage.drawStateBits = 0x21;
	Arrange( tests, 1 );
	ExpectStages( 1, -1, NULL, 0, DIFFUSE, "an interaction stage blended zero, one, alone" );

	// the same under a map stage the base pass draws
	InitInteractionStage( tests[ 0 ], ON, DIFFUSE );
	tests[ 0 ].stage.drawStateBits = 0x21;
	InitStage( tests[ 1 ], ON );
	AddTexture( tests[ 1 ], MAP, GLOW );
	Arrange( tests, 2 );
	ExpectStages( 2, 1, GLOW, 0, DIFFUSE, "an interaction stage blended zero, one, then a map" );

	// a diffuse map in a stage whose program is not an interaction program: the
	// base pass draws it, and the interaction lights the interaction stage
	InitStage( tests[ 0 ], ON );
	tests[ 0 ].stage.renderProgram = UNLIT;
	AddTexture( tests[ 0 ], DIFFUSE_MAP, DIFFUSE );
	InitInteractionStage( tests[ 1 ], ON, OTHER_DIFFUSE );
	Arrange( tests, 2 );
	ExpectStages( 2, 0, DIFFUSE, 1, OTHER_DIFFUSE, "an unlit program's diffuse map, then an interaction stage" );

	// a depth stage is never lit
	InitInteractionStage( tests[ 0 ], ON, DIFFUSE );
	tests[ 0 ].stage.depthStage = true;
	InitInteractionStage( tests[ 1 ], ON, OTHER_DIFFUSE );
	Arrange( tests, 2 );
	ExpectStages( 2, 0, DIFFUSE, 1, OTHER_DIFFUSE, "a depth stage, then an interaction stage" );

	// a switched-off interaction stage is never lit, and a material with no stage
	// OpenGL's interaction pass draws is not lit at all
	InitInteractionStage( tests[ 0 ], OFF, OTHER_DIFFUSE );
	InitStage( tests[ 1 ], ON );
	AddTexture( tests[ 1 ], MAP, GLOW );
	Arrange( tests, 2 );
	ExpectStages( 2, 1, GLOW, -1, NULL, "a switched-off interaction stage, then a map" );

	// the first of two stages OpenGL's interaction pass draws, with its own diffuse
	// map, whatever the order of its textures
	InitStage( tests[ 0 ], ON );
	AddTexture( tests[ 0 ], MAP, GLOW );
	InitStage( tests[ 1 ], ON );
	tests[ 1 ].stage.drawStateBits = 0x21;
	tests[ 1 ].stage.renderProgram = INTERACTION;
	AddTexture( tests[ 1 ], BUMP_MAP, BUMP );
	AddTexture( tests[ 1 ], DIFFUSE_MAP, DIFFUSE );
	InitInteractionStage( tests[ 2 ], ON, OTHER_DIFFUSE );
	tests[ 2 ].stage.drawStateBits = 0x21;
	Arrange( tests, 3 );
	ExpectStages( 3, 0, GLOW, 1, DIFFUSE, "a map, then two interaction stages blended zero, one" );
}

// The texture matrices of #510, on stages of the shapes the issue names
static const sdDeclRenderBinding* const DIFFUSE_S = Binding( 5 );
static const sdDeclRenderBinding* const DIFFUSE_T = Binding( 6 );
static const sdDeclRenderBinding* const BUMP_S = Binding( 7 );
static const sdDeclRenderBinding* const BUMP_T = Binding( 8 );
static const sdDeclRenderBinding* const SPECULAR_S = Binding( 9 );
static const sdDeclRenderBinding* const SPECULAR_T = Binding( 10 );

static vulkanTextureMatrixBindings_t MatrixBindings() {
	vulkanTextureMatrixBindings_t bindings;
	bindings.rows[ VULKAN_DIFFUSE_MAP ][ 0 ] = DIFFUSE_S;
	bindings.rows[ VULKAN_DIFFUSE_MAP ][ 1 ] = DIFFUSE_T;
	bindings.rows[ VULKAN_BUMP_MAP ][ 0 ] = BUMP_S;
	bindings.rows[ VULKAN_BUMP_MAP ][ 1 ] = BUMP_T;
	bindings.rows[ VULKAN_SPECULAR_MAP ][ 0 ] = SPECULAR_S;
	bindings.rows[ VULKAN_SPECULAR_MAP ][ 1 ] = SPECULAR_T;
	return bindings;
}

// The registers the matrices below read: the constants a material's expressions
// leave there
enum {
	R_ZERO, R_ONE, R_TWO, R_FOUR, R_HALF, R_SCROLL, R_QUARTER,
	NUM_MATRIX_REGISTERS
};
static const float matrixRegisters[ NUM_MATRIX_REGISTERS ] = { 0.0f, 1.0f, 2.0f, 4.0f, 0.5f, 0.375f, 0.25f };

struct matrixStage_t {
	materialStage_t			stage;
	stageVector_t			vectors[ 6 ];
	stageTextureMatrix_t	matrices[ 3 ];
};

static void InitMatrixStage( matrixStage_t& test ) {
	std::memset( &test, 0, sizeof( test ) );
	test.stage.vectors = test.vectors;
	test.stage.textureMatrices = test.matrices;
}

// A texture matrix: a bare scale, scroll or rotate (diffuseMatrix_s and _t), or a
// textureMatrix block for one map; s = sScale * s + sOffset, t = tScale * t + tOffset
static void AddMatrix( matrixStage_t& test, const sdDeclRenderBinding* s, const sdDeclRenderBinding* t,
	int sScale, int sOffset, int tScale, int tOffset ) {
	stageTextureMatrix_t& matrix = test.matrices[ test.stage.numTextureMatrices++ ];
	matrix.renderBinding_s = s;
	matrix.renderBinding_t = t;
	const int rows[ 2 ][ 3 ] = { { sScale, R_ZERO, sOffset }, { R_ZERO, tScale, tOffset } };
	std::memcpy( matrix.matrix, rows, sizeof( rows ) );
	if ( s == DIFFUSE_S ) {
		test.stage.diffuseTextureMatrix = &matrix;	// as idMaterial::FinishStage finds it
	}
}

// A matrix row given as a vector (x, y the factors, w the offset), as
// idMaterial::CompleteInterationStage adds each row that has no matrix, with its
// default
static void AddRow( matrixStage_t& test, const sdDeclRenderBinding* binding, int x, int y, int w ) {
	stageVector_t& vector = test.vectors[ test.stage.numVectors++ ];
	vector.renderBinding = binding;
	vector.registers[ 0 ] = x;
	vector.registers[ 1 ] = y;
	vector.registers[ 2 ] = R_ZERO;
	vector.registers[ 3 ] = w;
}

static void AddIdentityRows( matrixStage_t& test, const sdDeclRenderBinding* s, const sdDeclRenderBinding* t ) {
	AddRow( test, s, R_ONE, R_ZERO, R_ZERO );
	AddRow( test, t, R_ZERO, R_ONE, R_ZERO );
}

static const char* const mapNames[ VULKAN_INTERACTION_MAPS ] = { "diffuse", "bump", "specular" };

// The matrix of one map: s = ( a, b, c ), t = ( d, e, f )
static void ExpectMatrix( const matrixStage_t& test, int map, float a, float b, float c, float d, float e, float f,
	const char* what ) {
	vulkanTextureMatrix_t matrices[ VULKAN_INTERACTION_MAPS ];
	VulkanInteractionTextureMatrices( &test.stage, matrixRegisters, MatrixBindings(), matrices );
	const float expected[ 2 ][ 3 ] = { { a, b, c }, { d, e, f } };
	bool same = true;
	for ( int row = 0; row < 2; ++row ) {
		for ( int column = 0; column < 3; ++column ) {
			same &= matrices[ map ].rows[ row ][ column ] == expected[ row ][ column ];
		}
	}
	if ( !same ) {
		const float ( *got )[ 3 ] = matrices[ map ].rows;
		std::printf( "  %s map: s ( %g, %g, %g ), t ( %g, %g, %g ); expected s ( %g, %g, %g ), t ( %g, %g, %g )\n",
			mapNames[ map ], got[ 0 ][ 0 ], got[ 0 ][ 1 ], got[ 0 ][ 2 ], got[ 1 ][ 0 ], got[ 1 ][ 1 ], got[ 1 ][ 2 ],
			a, b, c, d, e, f );
	}
	Expect( same, va( "%s: the %s map's matrix", what, mapNames[ map ] ) );
}

static void TestTextureMatrices() {
	matrixStage_t test;

	// factory_treads' shape: a bare scroll moves the diffuse map; the bump and specular
	// maps keep their default rows, unmoved
	InitMatrixStage( test );
	AddMatrix( test, DIFFUSE_S, DIFFUSE_T, R_ONE, R_SCROLL, R_ONE, R_ZERO );
	AddIdentityRows( test, BUMP_S, BUMP_T );
	AddIdentityRows( test, SPECULAR_S, SPECULAR_T );
	ExpectMatrix( test, VULKAN_DIFFUSE_MAP, 1, 0, 0.375f, 0, 1, 0, "a bare scroll" );
	ExpectMatrix( test, VULKAN_BUMP_MAP, 1, 0, 0, 0, 1, 0, "a bare scroll" );
	ExpectMatrix( test, VULKAN_SPECULAR_MAP, 1, 0, 0, 0, 1, 0, "a bare scroll" );

	// sh_grate_01's shape: a bare scale, the same
	InitMatrixStage( test );
	AddMatrix( test, DIFFUSE_S, DIFFUSE_T, R_TWO, R_ZERO, R_TWO, R_ZERO );
	AddIdentityRows( test, BUMP_S, BUMP_T );
	AddIdentityRows( test, SPECULAR_S, SPECULAR_T );
	ExpectMatrix( test, VULKAN_DIFFUSE_MAP, 2, 0, 0, 0, 2, 0, "a bare scale" );
	ExpectMatrix( test, VULKAN_BUMP_MAP, 1, 0, 0, 0, 1, 0, "a bare scale" );
	ExpectMatrix( test, VULKAN_SPECULAR_MAP, 1, 0, 0, 0, 1, 0, "a bare scale" );

	// a_wire_fence2's shape: the diffuse and bump maps scaled by 2, the specular map by 4
	InitMatrixStage( test );
	AddMatrix( test, DIFFUSE_S, DIFFUSE_T, R_TWO, R_ZERO, R_TWO, R_ZERO );
	AddMatrix( test, BUMP_S, BUMP_T, R_TWO, R_ZERO, R_TWO, R_ZERO );
	AddMatrix( test, SPECULAR_S, SPECULAR_T, R_FOUR, R_ZERO, R_FOUR, R_ZERO );
	ExpectMatrix( test, VULKAN_DIFFUSE_MAP, 2, 0, 0, 0, 2, 0, "a specular map scaled apart" );
	ExpectMatrix( test, VULKAN_BUMP_MAP, 2, 0, 0, 0, 2, 0, "a specular map scaled apart" );
	ExpectMatrix( test, VULKAN_SPECULAR_MAP, 4, 0, 0, 0, 4, 0, "a specular map scaled apart" );

	// fake_gui_bottom's shape: the diffuse and bump maps scaled and offset, the specular
	// map scaled the same but not offset
	InitMatrixStage( test );
	AddMatrix( test, DIFFUSE_S, DIFFUSE_T, R_ONE, R_ZERO, R_HALF, R_HALF );
	AddMatrix( test, BUMP_S, BUMP_T, R_ONE, R_ZERO, R_HALF, R_HALF );
	AddMatrix( test, SPECULAR_S, SPECULAR_T, R_ONE, R_ZERO, R_HALF, R_ZERO );
	ExpectMatrix( test, VULKAN_DIFFUSE_MAP, 1, 0, 0, 0, 0.5f, 0.5f, "a specular map offset apart" );
	ExpectMatrix( test, VULKAN_BUMP_MAP, 1, 0, 0, 0, 0.5f, 0.5f, "a specular map offset apart" );
	ExpectMatrix( test, VULKAN_SPECULAR_MAP, 1, 0, 0, 0, 0.5f, 0, "a specular map offset apart" );

	// a row given as a vector: x and y the factors, w the offset
	InitMatrixStage( test );
	AddMatrix( test, DIFFUSE_S, DIFFUSE_T, R_TWO, R_ZERO, R_TWO, R_ZERO );
	AddRow( test, BUMP_S, R_FOUR, R_ZERO, R_QUARTER );
	AddRow( test, BUMP_T, R_ZERO, R_HALF, R_ZERO );
	ExpectMatrix( test, VULKAN_BUMP_MAP, 4, 0, 0.25f, 0, 0.5f, 0, "a bump matrix given as vectors" );
	ExpectMatrix( test, VULKAN_SPECULAR_MAP, 1, 0, 0, 0, 1, 0, "a specular map with no matrix rows" );

	// a stage with no texture matrix: the diffuse map unmoved, as SetRenderBindings sets it
	// whatever its diffuseMatrix rows say; the others from their rows
	InitMatrixStage( test );
	AddRow( test, DIFFUSE_S, R_TWO, R_ZERO, R_ZERO );
	AddRow( test, DIFFUSE_T, R_ZERO, R_TWO, R_ZERO );
	AddRow( test, SPECULAR_S, R_TWO, R_ZERO, R_HALF );
	AddRow( test, SPECULAR_T, R_ZERO, R_TWO, R_ZERO );
	ExpectMatrix( test, VULKAN_DIFFUSE_MAP, 1, 0, 0, 0, 1, 0, "no texture matrix" );
	ExpectMatrix( test, VULKAN_SPECULAR_MAP, 2, 0, 0.5f, 0, 2, 0, "no texture matrix" );

	// no stage: all three unmoved
	vulkanTextureMatrix_t matrices[ VULKAN_INTERACTION_MAPS ];
	VulkanInteractionTextureMatrices( NULL, matrixRegisters, MatrixBindings(), matrices );
	bool identity = true;
	for ( int map = 0; map < VULKAN_INTERACTION_MAPS; ++map ) {
		identity &= matrices[ map ].rows[ 0 ][ 0 ] == 1.0f && matrices[ map ].rows[ 0 ][ 1 ] == 0.0f &&
			matrices[ map ].rows[ 0 ][ 2 ] == 0.0f && matrices[ map ].rows[ 1 ][ 0 ] == 0.0f &&
			matrices[ map ].rows[ 1 ][ 1 ] == 1.0f && matrices[ map ].rows[ 1 ][ 2 ] == 0.0f;
	}
	Expect( identity, "no stage: every map unmoved" );
}

// Foliage lighting flags, high-spec amblit ambient drop, and dynamic face culling (#493)
static void TestFoliageAndCull() {
	Expect( VulkanProgramIsFoliageInteraction( "interaction/foliage" ), "interaction/foliage is foliage" );
	Expect( VulkanProgramIsFoliageInteraction( "interaction/foliage_instance" ), "interaction/foliage_instance is foliage" );
	Expect( VulkanProgramIsFoliageInteraction( "Interaction/Foliage_Fallback" ), "foliage match is case-insensitive" );
	Expect( !VulkanProgramIsFoliageInteraction( "interaction/basic" ), "interaction/basic is not foliage" );
	Expect( !VulkanProgramIsFoliageInteraction( "ambient/basic_alphatest" ), "ambient/basic_alphatest is not foliage" );
	Expect( !VulkanProgramIsFoliageInteraction( NULL ), "NULL program name is not foliage" );

	Expect( VulkanInteractionLightFlags( false, false, false, false ) == 0.0f, "light flags: none" );
	Expect( VulkanInteractionLightFlags( true, false, false, false ) == 1.0f, "light flags: directional" );
	Expect( VulkanInteractionLightFlags( false, true, false, false ) == 2.0f, "light flags: twoSided" );
	Expect( VulkanInteractionLightFlags( false, false, true, false ) == 4.0f, "light flags: notLitTerrain" );
	Expect( VulkanInteractionLightFlags( false, false, false, true ) == 8.0f, "light flags: foliage" );
	Expect( VulkanInteractionLightFlags( true, false, false, true ) == 9.0f, "light flags: directional + foliage" );
	Expect( VulkanInteractionLightFlags( true, true, true, true ) == 15.0f, "light flags: all four bits distinct" );

	// High-spec foliage (machineSpec 3) omits $ambientAvgColor; fallback (spec < 3) keeps it
	Expect( VulkanFoliageAmblitDropsAmbient( "interaction/foliage", 3, 3, true ),
		"foliage at gpuSpec 3 drops flat amblit ambient" );
	Expect( VulkanFoliageAmblitDropsAmbient( "interaction/foliage", 4, 3, true ),
		"foliage above machineSpec drops flat amblit ambient" );
	Expect( VulkanFoliageAmblitDropsAmbient( "interaction/foliage_instance", 3, 3, true ),
		"foliage_instance at gpuSpec 3 drops flat amblit ambient" );
	Expect( VulkanFoliageAmblitDropsAmbient( "interaction/foliage_amblit", 0, 3, false ),
		"foliage without fallback drops flat amblit ambient" );
	Expect( !VulkanFoliageAmblitDropsAmbient( "interaction/foliage", 2, 3, true ),
		"foliage at gpuSpec 2 uses fallback and keeps flat amblit ambient" );
	Expect( !VulkanFoliageAmblitDropsAmbient( "interaction/foliage", 0, 3, true ),
		"foliage at gpuSpec 0 uses fallback and keeps flat amblit ambient" );
	Expect( !VulkanFoliageAmblitDropsAmbient( "interaction/foliage_fallback", 3, 0, false ),
		"explicit foliage_fallback keeps flat amblit ambient" );
	Expect( !VulkanFoliageAmblitDropsAmbient( "interaction/foliage_FALLBACK_amblit", 3, 0, false ),
		"case-insensitive _FALLBACK keeps flat amblit ambient" );
	Expect( !VulkanFoliageAmblitDropsAmbient( "interaction/basic", 3, 3, true ),
		"non-foliage keeps flat amblit ambient" );
	Expect( !VulkanFoliageAmblitDropsAmbient( NULL, 3, 3, true ),
		"NULL program keeps flat amblit ambient" );

	// Dynamic cull mode mirrors GL_Cull (CT_FRONT_SIDED -> FRONT_BIT=1, CT_BACK_SIDED -> BACK_BIT=2, CT_TWO_SIDED -> NONE=0)
	Expect( VulkanInteractionCullMode( CT_FRONT_SIDED, false ) == 1u, "front-sided culls FRONT_BIT" );
	Expect( VulkanInteractionCullMode( CT_FRONT_SIDED, true ) == 2u, "mirrored front-sided culls BACK_BIT" );
	Expect( VulkanInteractionCullMode( CT_BACK_SIDED, false ) == 2u, "back-sided culls BACK_BIT" );
	Expect( VulkanInteractionCullMode( CT_BACK_SIDED, true ) == 1u, "mirrored back-sided culls FRONT_BIT" );
	Expect( VulkanInteractionCullMode( CT_TWO_SIDED, false ) == 0u, "two-sided culls NONE" );
	Expect( VulkanInteractionCullMode( CT_TWO_SIDED, true ) == 0u, "mirrored two-sided culls NONE" );
	Expect( VulkanInteractionCullMode( CT_INVALID, false ) == 0u, "invalid cull type culls NONE" );
	Expect( VulkanInteractionCullMode( CT_INVALID, true ) == 0u, "mirrored invalid cull type culls NONE" );
}

int main() {
	TestStageChoice();
	TestInteractionFilter();
	TestTextureMatrices();
	TestFoliageAndCull();

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: the Vulkan raster passes draw each surface with the stage the base pass drew, "
		"or else the first OpenGL's interaction pass draws, each of its maps with its own texture matrix\n" );
	return 0;
}
