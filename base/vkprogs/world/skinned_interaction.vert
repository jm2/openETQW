#version 450

// interaction.vert for GPU-skinned surfaces (the viewmodel, players, flags,
// vehicles): the same model-space outputs, skinned with the joint palette the
// base pass used, so the interaction meets the base pass's depth.
// OPENETQW_INTERACTION_PER_MAP_MATRICES as in interaction.vert (#535).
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
layout( location = 8 ) in uvec4 inJointRows;
layout( location = 9 ) in vec4 inJointWeights;

layout( std140, set = 1, binding = 0 ) uniform JointPalette {
	vec4 rows[ 210 ];
} jointPalette;

layout( push_constant ) uniform InteractionPushConstants {
	mat4 modelViewProjection;
	vec4 color;
	vec3 textureMatrixS;
	uint packedRotationXY;
	vec3 textureMatrixT;
	uint packedRotationZW;
	vec4 parameters;
	vec4 lightOriginRadius;
	vec4 lightColorDirectional;
#if OPENETQW_INTERACTION_PER_MAP_MATRICES
	vec4 bumpMatrixS;		// the bump and specular maps' texture matrices (interaction.vert, #510)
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

void blendedJointRows( out vec4 row0, out vec4 row1, out vec4 row2 ) {
	vec4 weights = inJointWeights;
	float total = dot( weights, vec4( 1.0 ) );
	weights = total > 0.0 ? weights / total : vec4( 1.0, 0.0, 0.0, 0.0 );
	row0 = jointPalette.rows[ inJointRows.x ] * weights.x + jointPalette.rows[ inJointRows.y ] * weights.y +
		jointPalette.rows[ inJointRows.z ] * weights.z + jointPalette.rows[ inJointRows.w ] * weights.w;
	row1 = jointPalette.rows[ inJointRows.x + 1u ] * weights.x + jointPalette.rows[ inJointRows.y + 1u ] * weights.y +
		jointPalette.rows[ inJointRows.z + 1u ] * weights.z + jointPalette.rows[ inJointRows.w + 1u ] * weights.w;
	row2 = jointPalette.rows[ inJointRows.x + 2u ] * weights.x + jointPalette.rows[ inJointRows.y + 2u ] * weights.y +
		jointPalette.rows[ inJointRows.z + 2u ] * weights.z + jointPalette.rows[ inJointRows.w + 2u ] * weights.w;
}

vec3 skinValue( vec3 value, float translation, vec4 row0, vec4 row1, vec4 row2 ) {
	vec4 inputValue = vec4( value, translation );
	return vec3( dot( row0, inputValue ), dot( row1, inputValue ), dot( row2, inputValue ) );
}

vec3 unpackDirection( vec2 packedDirection, uint zSign ) {
	float z = sqrt( max( 0.0, 1.0 - dot( packedDirection, packedDirection ) ) );
	if ( zSign == 0u ) {
		z = -z;
	}
	return normalize( vec3( packedDirection, z ) );
}

void main() {
	vec4 row0, row1, row2;
	blendedJointRows( row0, row1, row2 );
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
	vec3 normal = normalize( skinValue( unpackDirection( inPackedNormal, inNormalSign ), 0.0, row0, row1, row2 ) );
	vec3 tangent = normalize( skinValue( unpackDirection( inPackedTangent, inTangentSign ), 0.0, row0, row1, row2 ) );
	fragmentNormal = normal;
	fragmentTangent = tangent;
	fragmentBitangent = normalize( cross( normal, tangent ) ) * ( float( inBitangentSign ) - 1.0 );
	vec3 position = skinValue( inPosition, 1.0, row0, row1, row2 );
	fragmentPosition = position;
	gl_Position = pc.modelViewProjection * vec4( position, 1.0 );
	// The base pass skins in skinned_material.vert, a separate program, and a few
	// pixels of a skinned surface then miss its depth under LEQUAL (Adreno; the
	// Titan's lit mean drops about 7% without this).  A small clip-space pull
	// towards the viewer, fixed in NDC so it holds in the viewmodel's narrow range.
	gl_Position.z -= 2.0e-5 * gl_Position.w;
}
