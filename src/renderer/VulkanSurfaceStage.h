// SPDX-License-Identifier: GPL-3.0-or-later
// What the Vulkan raster passes take from a surface's material stages: the stage
// the base pass draws (VulkanBaseStage), and the one the light, ambient and fog
// passes draw over it (VulkanInteractionStage).  Pure functions over the stage
// structs, so the unit suite can run them on synthetic stages
// (tests/VulkanSurfaceStageTest.cpp).

#ifndef __VULKAN_SURFACE_STAGE_H__
#define __VULKAN_SURFACE_STAGE_H__

// What the stage choice needs from the renderer: the render bindings it prefers,
// the placeholder images it ranks low, and two questions about images and one
// about render programs that it doesn't look into itself.  Any pointer may be
// NULL (no render bindings or no image manager yet), which then matches nothing.
struct vulkanStageChoiceContext_t {
	const sdDeclRenderBinding*	diffuseMap;
	const sdDeclRenderBinding*	map;
	const sdDeclRenderBinding*	cinematicY;
	const idImage*				placeholders[ 3 ];	// the white, black and grey images
	// true for an image that can be drawn: not NULL, and not the default image a
	// missing file left
	bool						( *imageUsable )( const idImage* image );
	// the image of the MegaTexture's coarsest level, or NULL while it has none
	idImage*					( *megaTextureImage )( idMegaTexture* megaTexture );
	// true for a render program that OpenGL's interaction pass draws its stage
	// with (sdDeclRenderProgram::IsInteraction)
	bool						( *programIsInteraction )( const sdDeclRenderProgram* program );
};

struct vulkanStageChoice_t {
	const materialStage_t*		stage;			// NULL: no stage draws the surface
	idImage*					image;
	idMegaTexture*				megaTexture;	// the stage's MegaTexture, if it is one
};

// A stage that blends with zero and one (GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE)
// leaves the colour as it was.
inline bool VulkanStageDrawsNothing( const materialStage_t& stage ) {
	return ( stage.drawStateBits & 0xFF ) == 0x21;
}

// The score the base pass ranks a texture by: a diffuse map (100) over a map (90)
// over a cinematic (80) over any other binding (10), less 50 for a placeholder
// image.  False for a texture that can't be drawn.
inline bool VulkanTextureScore( const stageTexture_t& texture, const vulkanStageChoiceContext_t& context,
	int& score ) {
	if ( context.imageUsable == NULL || !context.imageUsable( texture.image ) ) {
		return false;
	}
	score = 10;
	if ( context.diffuseMap != NULL && texture.renderBinding == context.diffuseMap ) {
		score = 100;
	} else if ( context.map != NULL && texture.renderBinding == context.map ) {
		score = 90;
	} else if ( context.cinematicY != NULL && texture.renderBinding == context.cinematicY ) {
		score = 80;
	}
	for ( int placeholder = 0; placeholder < 3; ++placeholder ) {
		if ( context.placeholders[ placeholder ] != NULL &&
			texture.image == context.placeholders[ placeholder ] ) {
			score -= 50;
			break;
		}
	}
	return true;
}

// Whether OpenGL's interaction pass draws a stage: RB_ARB2_UseStage( stage,
// registers, RBP_INTERACTION ) (draw_new.cpp), a stage whose condition register
// is not 0, that is not a depth stage, and whose render program is an
// interaction program.  Its blend is not asked: the light pass sets its own, so a
// stage blended zero, one is lit there.
inline bool VulkanInteractionDrawsStage( const materialStage_t& stage, const float* registers,
	const vulkanStageChoiceContext_t& context ) {
	return registers != NULL && registers[ stage.conditionRegister ] != 0.0f && !stage.depthStage &&
		stage.renderProgram != NULL && context.programIsInteraction != NULL &&
		context.programIsInteraction( stage.renderProgram );
}

// The stage the base pass draws a surface with, and its image.  A stage whose
// condition register is 0, or that draws nothing, is skipped.  A MegaTexture stage
// whose coarsest level has an image wins over any texture.  Otherwise the
// stage of the best texture (VulkanTextureScore); the first of equal textures
// wins.
inline vulkanStageChoice_t VulkanBaseStage( const materialStage_t* stages, int numStages,
	const float* registers, const vulkanStageChoiceContext_t& context ) {
	vulkanStageChoice_t choice = { NULL, NULL, NULL };
	if ( stages == NULL || registers == NULL ) {
		return choice;
	}
	int selectedScore = -0x7fffffff;
	for ( int stageIndex = 0; stageIndex < numStages; ++stageIndex ) {
		const materialStage_t* stage = &stages[ stageIndex ];
		if ( registers[ stage->conditionRegister ] == 0.0f || VulkanStageDrawsNothing( *stage ) ) {
			continue;
		}
		if ( stage->megaTexture != NULL ) {
			idImage* levelImage = context.megaTextureImage != NULL ?
				context.megaTextureImage( stage->megaTexture ) : NULL;
			if ( levelImage != NULL ) {
				choice.stage = stage;
				choice.image = levelImage;
				choice.megaTexture = stage->megaTexture;
				selectedScore = 10000;
			}
			continue;
		}
		for ( int textureIndex = 0; textureIndex < stage->numTextures; ++textureIndex ) {
			const stageTexture_t& texture = stage->textures[ textureIndex ];
			int score;
			if ( !VulkanTextureScore( texture, context, score ) ) {
				continue;
			}
			if ( score > selectedScore ) {
				choice.stage = stage;
				choice.image = texture.image;
				choice.megaTexture = NULL;
				selectedScore = score;
			}
		}
	}
	return choice;
}

// The stage the light, ambient and fog passes draw a surface with
// (DrawVulkanLightInteraction): the one the base pass drew, so they light the
// texture that is on the screen (#508), where OpenGL's interaction pass draws that
// stage (VulkanInteractionDrawsStage).  They took the first stage with a texture,
// whatever its condition register said, and a material-wide diffusemap becomes
// the material's last stage (idMaterial::ParseMaterial): a material with a glow
// stage was lit with the glow's texture, without its bump and specular maps.
// Where OpenGL's interaction pass would not draw the base pass's stage (it has no
// interaction program, or the base pass drew nothing: it skips a stage blended
// zero, one, which the light pass lights), the first stage it would draw, with
// that stage's MegaTexture level or its best texture (NULL image: none can be
// drawn).  No stage: OpenGL's interaction pass draws none, and nothing is lit.
inline vulkanStageChoice_t VulkanInteractionStage( const materialStage_t* stages, int numStages,
	const float* registers, const vulkanStageChoiceContext_t& context ) {
	const vulkanStageChoice_t base = VulkanBaseStage( stages, numStages, registers, context );
	if ( base.stage != NULL && VulkanInteractionDrawsStage( *base.stage, registers, context ) ) {
		return base;
	}
	vulkanStageChoice_t choice = { NULL, NULL, NULL };
	if ( stages == NULL || registers == NULL ) {
		return choice;
	}
	for ( int stageIndex = 0; stageIndex < numStages; ++stageIndex ) {
		const materialStage_t* stage = &stages[ stageIndex ];
		if ( !VulkanInteractionDrawsStage( *stage, registers, context ) ) {
			continue;
		}
		choice.stage = stage;
		if ( stage->megaTexture != NULL ) {
			choice.image = context.megaTextureImage != NULL ? context.megaTextureImage( stage->megaTexture ) : NULL;
			choice.megaTexture = choice.image != NULL ? stage->megaTexture : NULL;
			return choice;
		}
		int selectedScore = -0x7fffffff;
		for ( int textureIndex = 0; textureIndex < stage->numTextures; ++textureIndex ) {
			const stageTexture_t& texture = stage->textures[ textureIndex ];
			int score;
			if ( VulkanTextureScore( texture, context, score ) && score > selectedScore ) {
				choice.image = texture.image;
				selectedScore = score;
			}
		}
		return choice;
	}
	return choice;
}

// The interaction's three maps, each with a texture matrix of its own in retail's
// interaction programs
enum vulkanInteractionMap_t {
	VULKAN_DIFFUSE_MAP,
	VULKAN_BUMP_MAP,
	VULKAN_SPECULAR_MAP,
	VULKAN_INTERACTION_MAPS
};

// The render bindings of each map's matrix rows ($diffuseMatrix_s and _t, $bumpMatrix_s
// and _t, $specularMatrix_s and _t); NULL matches nothing.
struct vulkanTextureMatrixBindings_t {
	const sdDeclRenderBinding*	rows[ VULKAN_INTERACTION_MAPS ][ 2 ];
};

// A texture matrix as the Vulkan shaders take it: for the s and the t row, the
// factors of the texture coordinate's s and t, and the offset.
struct vulkanTextureMatrix_t {
	float						rows[ 2 ][ 3 ];
};

inline void VulkanIdentityTextureMatrix( vulkanTextureMatrix_t& matrix ) {
	for ( int row = 0; row < 2; ++row ) {
		for ( int column = 0; column < 3; ++column ) {
			matrix.rows[ row ][ column ] = row == column ? 1.0f : 0.0f;
		}
	}
}

// The texture matrix of each of the interaction's maps for this stage, as
// idMaterial::SetRenderBindings sets the six bindings for the OpenGL interaction
// and retail's interaction programs read them (interaction/basic_vertex.inc and
// foliage_vertex.inc: a matrix for each map, #510):
// - first the stage's vectors: a row given as a vector (x and y the factors, w the
//   offset).  idMaterial::CompleteInterationStage gives each row of an
//   interaction stage that no texture matrix sets its binding's default;
// - then its texture matrices: a bare scale, rotate or scroll is the diffuse map's
//   alone, a textureMatrix block names its map;
// - a stage with no texture matrix draws its diffuse map unmoved, whatever its
//   diffuseMatrix rows say.
// A row that nothing sets stays unmoved.  Since #500 the bump and specular maps took
// the diffuse map's matrix.
inline void VulkanInteractionTextureMatrices( const materialStage_t* stage, const float* registers,
	const vulkanTextureMatrixBindings_t& bindings, vulkanTextureMatrix_t matrices[ VULKAN_INTERACTION_MAPS ] ) {
	for ( int map = 0; map < VULKAN_INTERACTION_MAPS; ++map ) {
		VulkanIdentityTextureMatrix( matrices[ map ] );
	}
	if ( stage == NULL || registers == NULL ) {
		return;
	}
	for ( int vectorIndex = 0; vectorIndex < stage->numVectors; ++vectorIndex ) {
		const stageVector_t& vector = stage->vectors[ vectorIndex ];
		for ( int map = 0; map < VULKAN_INTERACTION_MAPS; ++map ) {
			for ( int row = 0; row < 2; ++row ) {
				if ( bindings.rows[ map ][ row ] != NULL && vector.renderBinding == bindings.rows[ map ][ row ] ) {
					matrices[ map ].rows[ row ][ 0 ] = registers[ vector.registers[ 0 ] ];
					matrices[ map ].rows[ row ][ 1 ] = registers[ vector.registers[ 1 ] ];
					matrices[ map ].rows[ row ][ 2 ] = registers[ vector.registers[ 3 ] ];
				}
			}
		}
	}
	for ( int matrixIndex = 0; matrixIndex < stage->numTextureMatrices; ++matrixIndex ) {
		const stageTextureMatrix_t& textureMatrix = stage->textureMatrices[ matrixIndex ];
		for ( int map = 0; map < VULKAN_INTERACTION_MAPS; ++map ) {
			for ( int row = 0; row < 2; ++row ) {
				const sdDeclRenderBinding* binding = row == 0 ? textureMatrix.renderBinding_s :
					textureMatrix.renderBinding_t;
				if ( bindings.rows[ map ][ row ] == NULL || binding != bindings.rows[ map ][ row ] ) {
					continue;
				}
				for ( int column = 0; column < 3; ++column ) {
					matrices[ map ].rows[ row ][ column ] = registers[ textureMatrix.matrix[ row ][ column ] ];
				}
			}
		}
	}
	if ( stage->numTextureMatrices == 0 ) {
		VulkanIdentityTextureMatrix( matrices[ VULKAN_DIFFUSE_MAP ] );
	}
}

// Retail's interaction/foliage* family (foliage_fragment.inc and
// foliage_fragment_fallback.inc): diffuse light is not attenuated by N.L or a
// bump map, so leaf cards take smooth crown shading from their vertex colours
// instead of per-card Lambertian contrast (#493).
inline bool VulkanProgramIsFoliageInteraction( const char* programName ) {
	return programName != NULL && idStr::Icmpn( programName, "interaction/foliage", 19 ) == 0;
}

// Bit flags packed into interaction.frag's lightColorDirectional.w:
// 1: directional sun, 2: two-sided material, 4: megaTexture/notlit_lit terrain,
// 8: interaction/foliage* (no N.L diffuse attenuation, #493).
inline float VulkanInteractionLightFlags( bool directional, bool twoSided, bool notLitTerrain,
	bool foliage ) {
	return ( directional ? 1.0f : 0.0f ) +
		( twoSided ? 2.0f : 0.0f ) +
		( notLitTerrain ? 4.0f : 0.0f ) +
		( foliage ? 8.0f : 0.0f );
}

// Under the sun with r_megaDrawMethod != 0, retail's high-spec foliage program
// (interaction/foliage[_instance]_amblit -> foliage_fragment.inc, machineSpec 3)
// omits $ambientAvgColor, whereas its fallback program
// (interaction/foliage[_instance]_fallback_amblit -> foliage_fragment_fallback.inc)
// adds $ambientAvgColor.  Match OpenGL's RB_ARB2_SelectProgram threshold so Vulkan
// matches retail 1.5 and OpenGL at both High (com_gpuSpec >= 3) and Low/Normal
// (com_gpuSpec < 3) presets (#493).
inline bool VulkanFoliageAmblitDropsAmbient( const char* programName, int effectiveGpuSpec,
	int programMachineSpec, bool hasFallback ) {
	if ( !VulkanProgramIsFoliageInteraction( programName ) ) {
		return false;
	}
	if ( idStr::FindText( programName, "_fallback", false ) >= 0 ) {
		return false;
	}
	return !hasFallback || effectiveGpuSpec >= programMachineSpec;
}

// Face culling for Vulkan's interaction/ambient/fog passes, matching OpenGL's
// GL_Cull (tr_backend.cpp): Doom 3 / ETQW front faces wind clockwise (so with
// VK_FRONT_FACE_COUNTER_CLOCKWISE and the negative-height viewport, CT_FRONT_SIDED
// culls VK_CULL_MODE_FRONT_BIT, as VulkanBackend.cpp's frontSidedCull).
// Returns VkCullModeFlags values (0=NONE, 1=FRONT_BIT, 2=BACK_BIT) so the header
// stays free of <vulkan/vulkan.h> for unit tests (#493).
inline unsigned int VulkanInteractionCullMode( int cullType, bool isMirror ) {
	if ( cullType == CT_TWO_SIDED || cullType == CT_INVALID ) {
		return 0u;	// VK_CULL_MODE_NONE
	}
	if ( cullType == CT_BACK_SIDED ) {
		return isMirror ? 1u : 2u;	// FRONT_BIT : BACK_BIT
	}
	return isMirror ? 2u : 1u;	// CT_FRONT_SIDED: BACK_BIT : FRONT_BIT
}

#endif // !__VULKAN_SURFACE_STAGE_H__
