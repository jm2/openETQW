// SPDX-License-Identifier: GPL-3.0-or-later
// Which lit interaction a device's push constants allow (#535).  Pure functions, so
// the unit suite can run them (tests/VulkanInteractionVariantTest.cpp).
//
// The lit pipelines (the light interaction, shadowed and not, the ambient cube, the
// atmosphere fog, the sun's terrain scale and their GPU-skinned forms) all draw with
// interaction.vert's or skinned_interaction.vert's push block: the light block, 40
// floats (160 bytes), then since #510 the bump and specular maps' texture matrices,
// 16 floats more (224 bytes).  Vulkan promises only 128 bytes, so:
//   224 bytes or more: VULKAN_INTERACTION_LIT_PER_MAP, each map with its own matrix;
//   160 to 223 bytes:  VULKAN_INTERACTION_LIT_40, the same lit pipelines with the bump
//                      and specular maps at the diffuse map's coordinates, as before #510;
//   below 160 bytes:   VULKAN_INTERACTION_ALBEDO, the old albedo pass (material.vert
//                      and .frag) and none of the lit pipelines.
// One set of shader sources serves both lit variants: CreateInteractionPipeline puts
// VulkanInteractionShaderDefine's line after each lit shader's #version line.  Floats
// 0-39 mean the same in both.

#ifndef __VULKAN_INTERACTION_VARIANT_H__
#define __VULKAN_INTERACTION_VARIANT_H__

// the minimum push-constant range, 128 bytes: what every pass but the lit ones uses
const int VULKAN_BASE_PUSH_FLOATS = 32;
// the lit interaction's light block (160 bytes); also the MegaTexture's levels in one draw
const int VULKAN_LIGHT_BLOCK_PUSH_FLOATS = 40;
// the light block and the bump and specular maps' texture matrices (224 bytes, #510)
const int VULKAN_INTERACTION_PUSH_FLOATS = 56;

enum vulkanInteractionVariant_t {
	VULKAN_INTERACTION_ALBEDO,			// no lit pipeline: the albedo pass
	VULKAN_INTERACTION_LIT_40,			// lit; bump and specular at the diffuse map's coordinates
	VULKAN_INTERACTION_LIT_PER_MAP		// lit; each map with its own texture matrix
};

// The floats of the push-constant range every pipeline layout shares: the largest
// tier (56, 40 or 32 floats) that fits the device's maxPushConstantsSize, or capBytes
// when that is above 0 and smaller (r_vkMaxPushConstantBytes).  Never below 32: every
// device has 128 bytes.
inline int VulkanPushConstantFloats( unsigned int deviceMaxBytes, int capBytes ) {
	unsigned int bytes = deviceMaxBytes;
	if ( capBytes > 0 && static_cast< unsigned int >( capBytes ) < bytes ) {
		bytes = static_cast< unsigned int >( capBytes );
	}
	if ( bytes >= sizeof( float ) * VULKAN_INTERACTION_PUSH_FLOATS ) {
		return VULKAN_INTERACTION_PUSH_FLOATS;
	}
	if ( bytes >= sizeof( float ) * VULKAN_LIGHT_BLOCK_PUSH_FLOATS ) {
		return VULKAN_LIGHT_BLOCK_PUSH_FLOATS;
	}
	return VULKAN_BASE_PUSH_FLOATS;
}

// The lit interaction a shared range of this many floats allows
inline vulkanInteractionVariant_t VulkanInteractionVariant( int pushConstantFloats ) {
	if ( pushConstantFloats >= VULKAN_INTERACTION_PUSH_FLOATS ) {
		return VULKAN_INTERACTION_LIT_PER_MAP;
	}
	if ( pushConstantFloats >= VULKAN_LIGHT_BLOCK_PUSH_FLOATS ) {
		return VULKAN_INTERACTION_LIT_40;
	}
	return VULKAN_INTERACTION_ALBEDO;
}

// The floats an interaction draw pushes: what its vertex shader's block declares
// (interaction.vert in either lit variant, material.vert for the albedo pass).  Never
// more than the range VulkanInteractionVariant was given, so a push stays inside the
// pipeline layout.
inline int VulkanInteractionPushFloats( vulkanInteractionVariant_t variant ) {
	switch ( variant ) {
		case VULKAN_INTERACTION_LIT_PER_MAP: return VULKAN_INTERACTION_PUSH_FLOATS;
		case VULKAN_INTERACTION_LIT_40: return VULKAN_LIGHT_BLOCK_PUSH_FLOATS;
		default: return VULKAN_BASE_PUSH_FLOATS;
	}
}

// The line CreateInteractionPipeline puts after the #version line of every shader of
// the lit pipelines.  interaction.vert and skinned_interaction.vert declare the bump
// and specular maps' matrices only when it is 1; a shader compiled without it (the
// vkCompileShader command) takes 1.
inline const char* VulkanInteractionShaderDefine( vulkanInteractionVariant_t variant ) {
	return variant == VULKAN_INTERACTION_LIT_PER_MAP ?
		"#define OPENETQW_INTERACTION_PER_MAP_MATRICES 1\n" :
		"#define OPENETQW_INTERACTION_PER_MAP_MATRICES 0\n";
}

// For the init log
inline const char* VulkanInteractionVariantName( vulkanInteractionVariant_t variant ) {
	switch ( variant ) {
		case VULKAN_INTERACTION_LIT_PER_MAP:
			return "lit, each map with its own texture matrix";
		case VULKAN_INTERACTION_LIT_40:
			return "lit, 40 floats: the bump and specular maps at the diffuse map's coordinates (as before #510)";
		default:
			return "none, the albedo pass: no lit interaction, ambient pass, fog or skinned lighting";
	}
}

// source with defines (whole lines) put after its #version line, which GLSL wants
// first, and a #line directive after them, so the compiler's line numbers still
// match the file.  A source without a #version line gets them at the start.
inline idStr VulkanShaderSourceWithDefines( const char* source, int length, const char* defines ) {
	int insertAt = 0;
	int linesBefore = 0;
	for ( int lineStart = 0, line = 0; lineStart < length; ++line ) {
		int lineEnd = lineStart;
		while ( lineEnd < length && source[ lineEnd ] != '\n' ) {
			++lineEnd;
		}
		int cursor = lineStart;
		while ( cursor < lineEnd && ( source[ cursor ] == ' ' || source[ cursor ] == '\t' ) ) {
			++cursor;
		}
		if ( cursor < lineEnd && source[ cursor ] == '#' ) {
			++cursor;
			while ( cursor < lineEnd && ( source[ cursor ] == ' ' || source[ cursor ] == '\t' ) ) {
				++cursor;
			}
			if ( lineEnd - cursor >= 7 && idStr::Cmpn( source + cursor, "version", 7 ) == 0 ) {
				insertAt = lineEnd < length ? lineEnd + 1 : length;
				linesBefore = line + 1;
				break;
			}
		}
		lineStart = lineEnd + 1;
	}
	idStr text;
	text.Append( source, insertAt );
	if ( insertAt > 0 && source[ insertAt - 1 ] != '\n' ) {
		text.Append( '\n' );	// a #version line the file ends on
	}
	text.Append( defines );
	text += "#line ";
	text += linesBefore + 1;
	text += "\n";
	text.Append( source + insertAt, length - insertAt );
	return text;
}

#endif // !__VULKAN_INTERACTION_VARIANT_H__
