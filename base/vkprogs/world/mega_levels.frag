#version 450

// MegaTexture terrain, every level in one draw: what mega_detail.frag blends level by
// level, from the coarsest (0), which covers the whole map, to the finest, which covers
// the ground nearest the view.  Read here from the finest down, and only as far as the
// levels read so far leave the ground uncovered.
//
// Level n covers 1 / 2^n of the map and repeats 2^n times over it; its offset moves its
// middle to the view, and it fades out over the last 1/32 towards its edge.  The detail
// texture is retail's (renderprogs megatexture/detail_fragment.inc):
// combined += combined * dot( mask( st ), 2 * detail( ( st - 0.5 ) * repeat ) - 1 ).

layout( set = 0, binding = 0 ) uniform sampler2D level0Texture;
layout( set = 0, binding = 1 ) uniform sampler2D level1Texture;
layout( set = 0, binding = 2 ) uniform sampler2D level2Texture;
layout( set = 0, binding = 3 ) uniform sampler2D level3Texture;
layout( set = 0, binding = 4 ) uniform sampler2D level4Texture;
layout( set = 0, binding = 5 ) uniform sampler2D level5Texture;
layout( set = 0, binding = 6 ) uniform sampler2D detailTexture;
layout( set = 0, binding = 7 ) uniform sampler2D detailMaskTexture;

layout( push_constant ) uniform MegaLevelsPushConstants {
	mat4 modelViewProjection;
	vec4 color;
	vec4 parameters;
	vec4 offsets12;
	vec4 offsets34;
	vec4 offset5Opacity45;
	vec4 opacity123;
} pc;

layout( location = 0 ) in vec2 fragmentTexCoord;
layout( location = 1 ) in vec4 fragmentColor;
layout( location = 0 ) out vec4 outColor;

float levelWeight( vec2 st, vec2 offset, float opacity ) {
	vec2 fromMiddle = abs( vec2( 0.5 ) - ( st + offset ) );
	return opacity * clamp( 16.0 - 32.0 * max( fromMiddle.x, fromMiddle.y ), 0.0, 1.0 );
}

// The branches differ between neighbouring pixels, so the samples take their gradients.
#define ADD_LEVEL( levelTexture, scale, offset, opacity ) \
	if ( uncovered > 0.0 ) { \
		float weight = levelWeight( fragmentTexCoord * scale, offset, opacity ); \
		if ( weight > 0.0 ) { \
			rgb += uncovered * weight * \
				textureGrad( levelTexture, fragmentTexCoord * scale, dx * scale, dy * scale ).rgb; \
			uncovered *= 1.0 - weight; \
		} \
	}

void main() {
	vec2 dx = dFdx( fragmentTexCoord );
	vec2 dy = dFdy( fragmentTexCoord );
	vec3 rgb = vec3( 0.0 );
	float uncovered = 1.0;
	ADD_LEVEL( level5Texture, 32.0, pc.offset5Opacity45.xy, pc.offset5Opacity45.w )
	ADD_LEVEL( level4Texture, 16.0, pc.offsets34.zw, pc.offset5Opacity45.z )
	ADD_LEVEL( level3Texture, 8.0, pc.offsets34.xy, pc.opacity123.z )
	ADD_LEVEL( level2Texture, 4.0, pc.offsets12.zw, pc.opacity123.y )
	ADD_LEVEL( level1Texture, 2.0, pc.offsets12.xy, pc.opacity123.x )
	if ( uncovered > 0.0 ) {
		rgb += uncovered * textureGrad( level0Texture, fragmentTexCoord, dx, dy ).rgb;
	}
	if ( pc.parameters.z > 0.0 ) {
		vec4 detail = texture( detailTexture, ( fragmentTexCoord - 0.5 ) * pc.parameters.z ) * 2.0 - 1.0;
		rgb += rgb * dot( texture( detailMaskTexture, fragmentTexCoord ), detail );
	}
	outColor = vec4( rgb * fragmentColor.rgb, 0.0 );
}
