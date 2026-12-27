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
- #510: the bump and specular maps take texture matrices of their own, as
  idMaterial::SetRenderBindings sets them for the OpenGL interaction.  Since
  #500 all three took the diffuse map's, so a bare scale or scroll (which is the
  diffuse map's alone) moved the bump and specular maps too.
- #505: the light, ambient and fog passes draw a surface with the depth bias the
  base pass drew it with.  They drew every surface with none, so a surface with a
  polygon offset failed their depth test against itself and was left with the
  flat ambient.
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

// The polygon offsets of #505, with r_offsetUnits' default (-600) and a slope factor
// (r_offsetFactor's default is 0, which would hide that term)
static const float OFFSET_UNITS = -600.0f;
static const float OFFSET_FACTOR = -1.0f;

// The light, ambient and fog passes draw the stage with the base pass's depth bias,
// expected: ( constant, 0, slope )
static void ExpectDepthBias( bool materialHasOffset, float materialOffset, const materialStage_t* stage,
	float constant, float slope, const char* what ) {
	const vulkanDepthBias_t base = VulkanPolygonOffsetDepthBias(
		VulkanStagePolygonOffset( materialHasOffset, materialOffset, stage ), OFFSET_UNITS, OFFSET_FACTOR );
	const vulkanDepthBias_t interaction = VulkanInteractionDepthBias( materialHasOffset, materialOffset, stage,
		OFFSET_UNITS, OFFSET_FACTOR );
	Expect( base.constantFactor == constant && base.clamp == 0.0f && base.slopeFactor == slope,
		va( "%s: the base pass's depth bias", what ) );
	if ( interaction.constantFactor != base.constantFactor || interaction.clamp != base.clamp ||
		interaction.slopeFactor != base.slopeFactor ) {
		std::printf( "  the interaction's depth bias ( %g, %g, %g ); the base pass's ( %g, %g, %g )\n",
			interaction.constantFactor, interaction.clamp, interaction.slopeFactor,
			base.constantFactor, base.clamp, base.slopeFactor );
	}
	Expect( interaction.constantFactor == base.constantFactor && interaction.clamp == base.clamp &&
		interaction.slopeFactor == base.slopeFactor,
		va( "%s: the light, ambient and fog passes take the base pass's depth bias", what ) );
}

static void TestDepthBias() {
	testStage_t test;
	InitInteractionStage( test, ON, DIFFUSE );

	// wall_plaster08_256_offset's shape: a material with polygonOffset
	ExpectDepthBias( true, 1.0f, &test.stage, -600.0f, -1.0f, "a material polygon offset" );
	ExpectDepthBias( true, 2.0f, &test.stage, -1200.0f, -1.0f, "a material polygon offset of 2" );

	// a stage's own offset wins over the material's
	test.stage.privatePolygonOffset = 0.5f;
	ExpectDepthBias( false, 0.0f, &test.stage, -300.0f, -1.0f, "a stage's privatePolygonOffset" );
	ExpectDepthBias( true, 2.0f, &test.stage, -300.0f, -1.0f, "a stage's offset over the material's" );

	// none: no bias at all, the slope term included
	test.stage.privatePolygonOffset = 0.0f;
	ExpectDepthBias( false, 0.0f, &test.stage, 0.0f, 0.0f, "no polygon offset" );
	ExpectDepthBias( false, 3.0f, &test.stage, 0.0f, 0.0f, "an offset value without MF_POLYGONOFFSET" );
	ExpectDepthBias( true, 1.0f, NULL, -600.0f, -1.0f, "a material polygon offset, no stage" );
}

int main() {
	TestStageChoice();
	TestTextureMatrices();
	TestDepthBias();

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: the Vulkan raster passes draw each surface with the stage and the depth bias the "
		"base pass drew, each of its maps with its own texture matrix\n" );
	return 0;
}
