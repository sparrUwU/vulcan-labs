#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;

layout(push_constant) uniform PushConstants {
    mat4 mvp;
    mat4 model;
} pushConstants;

layout(location = 0) out vec3 fragPosition;
layout(location = 1) out vec3 fragNormal;

void main() {
    vec4 worldPosition =
        pushConstants.model * vec4(inPosition, 1.0);

    gl_Position = pushConstants.mvp * vec4(inPosition, 1.0);

    fragPosition = worldPosition.xyz;
    fragNormal = mat3(transpose(inverse(pushConstants.model))) * inNormal;
}
