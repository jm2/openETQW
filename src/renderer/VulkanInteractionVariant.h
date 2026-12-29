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
// match the file.  Before #version GLSL allows only white space and comments, so the
// scan skips a leading UTF-8 byte order mark, white space and comments (a #version
// inside a comment does not count) and stops at anything else; a comment the #version
// line opens is read to its end, so the defines never land inside it.  As in GLSL, a
// line ends at LF, CR or CR LF (one line), and a backslash just before a line end
// joins the next line on (GLSL 4.20; before comments are removed), so a line comment
// or the #version line runs on across it.  A source without a #version line first
// gets them at the start.
inline idStr VulkanShaderSourceWithDefines( const char* source, int length, const char* defines ) {
	int pos = 0;
	if ( length >= 3 && static_cast< unsigned char >( source[ 0 ] ) == 0xEF &&
		static_cast< unsigned char >( source[ 1 ] ) == 0xBB && static_cast< unsigned char >( source[ 2 ] ) == 0xBF ) {
		pos = 3;	// the mark stays first
	}
	int insertAt = pos;
	int lineAfter = 1;	// the file's line number of the text after the defines
	bool versionLine = false;
	int line = 1;	// the line pos is on
	// the length of the line end at at: 2 for CR LF, 1 for LF or CR, else 0
	auto LineEnd = [&]( int at ) -> int {
		if ( at >= length ) {
			return 0;
		}
		if ( source[ at ] == '\r' ) {
			return at + 1 < length && source[ at + 1 ] == '\n' ? 2 : 1;
		}
		return source[ at ] == '\n' ? 1 : 0;
	};
	// at a backslash just before a line end, steps over both and counts the line
	auto SkipContinuation = [&]() -> bool {
		if ( pos >= length || source[ pos ] != '\\' || LineEnd( pos + 1 ) == 0 ) {
			return false;
		}
		pos += 1 + LineEnd( pos + 1 );
		++line;
		return true;
	};
	// skips the comment that starts at pos, if any, counting its lines; a line
	// comment stops at its line end
	auto SkipComment = [&]() -> bool {
		if ( pos + 1 >= length || source[ pos ] != '/' ) {
			return false;
		}
		if ( source[ pos + 1 ] == '/' ) {
			pos += 2;
			while ( pos < length && LineEnd( pos ) == 0 ) {
				if ( !SkipContinuation() ) {
					++pos;
				}
			}
			return true;
		}
		if ( source[ pos + 1 ] != '*' ) {
			return false;
		}
		pos += 2;
		while ( pos < length && !( source[ pos ] == '*' && pos + 1 < length && source[ pos + 1 ] == '/' ) ) {
			const int end = LineEnd( pos );
			if ( end > 0 ) {
				pos += end;
				++line;
			} else {
				++pos;
			}
		}
		pos = pos + 2 < length ? pos + 2 : length;
		return true;
	};
	while ( pos < length ) {
		const char c = source[ pos ];
		const int end = LineEnd( pos );
		if ( end > 0 ) {
			++line;
			pos += end;
		} else if ( c == ' ' || c == '\t' || c == '\f' || c == '\v' ) {
			++pos;
		} else if ( SkipContinuation() || SkipComment() ) {
			continue;
		} else {
			int cursor = pos + 1;
			while ( c == '#' && cursor < length && ( source[ cursor ] == ' ' || source[ cursor ] == '\t' ) ) {
				++cursor;
			}
			if ( c == '#' && length - cursor >= 7 && idStr::Cmpn( source + cursor, "version", 7 ) == 0 &&
				( length - cursor == 7 || !( idStr::CharIsAlpha( source[ cursor + 7 ] ) ||
					idStr::CharIsNumeric( source[ cursor + 7 ] ) || source[ cursor + 7 ] == '_' ) ) ) {
				// the directive's line, with any comment it opens and any line a
				// backslash joins on
				pos = cursor + 7;
				while ( pos < length && LineEnd( pos ) == 0 ) {
					if ( !SkipContinuation() && !SkipComment() ) {
						++pos;
					}
				}
				insertAt = pos + LineEnd( pos );
				lineAfter = line + 1;
				versionLine = true;
			}
			break;	// #version, or the first token that is not
		}
	}
	// idStr::Append( text, l ) reads text[ l ] before it checks l, so it would read one
	// past a source that has no NUL after it; these appends read only [ from, to )
	idStr text;
	auto AppendSource = [&]( int from, int to ) {
		for ( int at = from; at < to; ++at ) {
			text.Append( source[ at ] );
		}
	};
	AppendSource( 0, insertAt );
	if ( versionLine && ( insertAt == 0 || ( source[ insertAt - 1 ] != '\n' && source[ insertAt - 1 ] != '\r' ) ) ) {
		text.Append( '\n' );	// a #version line the file ends on
	}
	text.Append( defines );
	text += "#line ";
	text += lineAfter;
	text += "\n";
	AppendSource( insertAt, length );
	return text;
}

#endif // !__VULKAN_INTERACTION_VARIANT_H__
