#version 450

// One light's contribution to one surface, for the rasterized lighting path
// (no ray-query device).  The terms match vkprogs/raytracing/lighting.comp:
// N.L, (1 - d/r)^2 for point lights, and a directional sun, plus retail's
// specular (interaction.frag).  Lighting is done in the surface's model space;
// the CPU passes the light and the view origin in that space.
//
// OPENETQW_INTERACTION_PER_MAP_MATRICES (VulkanInteractionVariant.h, #535):
// CreateInteractionPipeline defines it after the #version line, 1 on a device with
// 224 bytes of push constants, which gives the bump and specular maps their own
// texture matrices (#510), and 0 on one with 160 to 223 bytes, whose block ends
// after the light block (160 bytes) and which moves the bump and specular maps by
// the diffuse map's matrix, as before #510.  Compiled on its own, it is 1.
#ifndef OPENETQW_INTERACTION_PER_MAP_MATRICES
#define OPENETQW_INTERACTION_PER_MAP_MATRICES 1
#endif

layout( location = 0 ) in vec3 inPosition;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec2 inPackedTexCoord;
layout( location = 3 ) in vec2 inPackedNormal;
layout( location = 4 ) in uint inNormalSign;
layout( location = 5 ) in vec2 inPackedTangent;
layout( location = 6 ) in uint inTangentSign;
layout( location = 7 ) in uint inBitangentSign;

layout( push_constant ) uniform InteractionPushConstants {
	mat4 modelViewProjection;
	vec4 color;
	vec3 textureMatrixS;
	uint packedRotationXY;
	vec3 textureMatrixT;
	uint packedRotationZW;
	vec4 parameters;
	vec4 lightOriginRadius;		// model space; for the sun: the direction towards it, w = 0
	vec4 lightColorDirectional;	// rgb, w = 1 for the sun
#if OPENETQW_INTERACTION_PER_MAP_MATRICES
	// the bump and specular maps' texture matrices, as textureMatrixS and T (xyz; w
	// unused): retail's interaction programs give each map its own (#510)
	vec4 bumpMatrixS;
	vec4 bumpMatrixT;
	vec4 specularMatrixS;
	vec4 specularMatrixT;
#endif
} pc;

layout( location = 0 ) out vec2 fragmentTexCoord;
layout( location = 1 ) out vec4 fragmentColor;
layout( location = 2 ) out vec3 fragmentPosition;
layout( location = 3 ) out vec3 fragmentTangent;
layout( location = 4 ) out vec3 fragmentBitangent;
layout( location = 5 ) out vec3 fragmentNormal;
layout( location = 6 ) out vec4 fragmentBumpSpecularTexCoord;	// xy: the bump map's, zw: the specular map's

vec3 unpackDirection( vec2 packedDirection, uint zSign ) {
	float z = sqrt( max( 0.0, 1.0 - dot( packedDirection, packedDirection ) ) );
	if ( zSign == 0u ) {
		z = -z;
	}
	return normalize( vec3( packedDirection, z ) );
}

void main() {
	vec2 texCoord = inPackedTexCoord * pc.parameters.y;
	fragmentTexCoord = vec2(
		dot( pc.textureMatrixS.xyz, vec3( texCoord, 1.0 ) ),
		dot( pc.textureMatrixT.xyz, vec3( texCoord, 1.0 ) )
	);
#if OPENETQW_INTERACTION_PER_MAP_MATRICES
	fragmentBumpSpecularTexCoord = vec4(
		dot( pc.bumpMatrixS.xyz, vec3( texCoord, 1.0 ) ),
		dot( pc.bumpMatrixT.xyz, vec3( texCoord, 1.0 ) ),
		dot( pc.specularMatrixS.xyz, vec3( texCoord, 1.0 ) ),
		dot( pc.specularMatrixT.xyz, vec3( texCoord, 1.0 ) )
	);
#else
	// 160 bytes: the bump and specular maps where the diffuse map is (before #510)
	fragmentBumpSpecularTexCoord = fragmentTexCoord.xyxy;
#endif
	// pc.color is not a colour here: rgb carries the view origin in model space
	// (interaction.frag's specular), or for MegaTexture terrain (a < 0) the
	// notlit term's scale
	fragmentColor = mix( vec4( 1.0 ), inColor, pc.parameters.x );
	vec3 normal = unpackDirection( inPackedNormal, inNormalSign );
	vec3 tangent = unpackDirection( inPackedTangent, inTangentSign );
	fragmentNormal = normal;
	fragmentTangent = tangent;
	fragmentBitangent = normalize( cross( normal, tangent ) ) *
		( float( inBitangentSign ) - 1.0 );
	fragmentPosition = inPosition;
	gl_Position = pc.modelViewProjection * vec4( inPosition, 1.0 );
}
