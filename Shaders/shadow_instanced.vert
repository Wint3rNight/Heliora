#version 450

// The shadow pass for instanced groups (step F5: the forest and the grass):
// shadow.vert with each copy's transform from the instance buffer instead
// of the push constant's. shadow.frag does the alpha test as before.

layout(location = 0) in vec3 pos;
layout(location = 2) in vec2 uv;
layout(location = 6) in mat4 instanceModel; // locations 6 to 9

layout(location = 0) out vec2 fragUV;

layout(push_constant) uniform ShadowPush {
  mat4 model; // unused here
  mat4 lightSpaceMatrix;
  uint albedoIdx;
  uint materialFlags;
  uint alphaCutoff255;
} pushShadow;

void main() {
  gl_Position = pushShadow.lightSpaceMatrix * (instanceModel * vec4(pos, 1.0));
  fragUV = uv;
}
