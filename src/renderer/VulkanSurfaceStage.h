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

#endif // !__VULKAN_SURFACE_STAGE_H__
