#version 450

// MegaTexture terrain, every level in one draw (mega_levels.frag).

layout( location = 0 ) in vec3 inPosition;
layout( location = 1 ) in vec4 inColor;
layout( location = 2 ) in vec2 inPackedTexCoord;

layout( push_constant ) uniform MegaLevelsPushConstants {
	mat4 modelViewProjection;
	vec4 color;
	vec4 parameters;		// x: 1 to use the vertex colour, y: the texture coordinates' scale,
					// z: the detail texture's repeat over the megatexture (0: no detail)
	vec4 offsets12;
	vec4 offsets34;
	vec4 offset5Opacity45;
	vec4 opacity123;
} pc;

layout( location = 0 ) out vec2 fragmentTexCoord;
layout( location = 1 ) out vec4 fragmentColor;

void main() {
	fragmentTexCoord = inPackedTexCoord * pc.parameters.y;
	fragmentColor = pc.color * mix( vec4( 1.0 ), inColor, pc.parameters.x );
	gl_Position = pc.modelViewProjection * vec4( inPosition, 1.0 );
}
