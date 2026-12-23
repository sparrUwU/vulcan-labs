#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;

// Динамические данные модели
layout(set = 0, binding = 2, std140) uniform ModelData {
    mat4 mvp;
    mat4 model;
} modelData;

layout(location = 0) out vec3 fragPosition;
layout(location = 1) out vec3 fragNormal;
layout(location = 2) out vec2 fragUV;

void main() {
    vec4 worldPosition =
        modelData.model * vec4(inPosition, 1.0);

    gl_Position =
        modelData.mvp * vec4(inPosition, 1.0);

    fragPosition = worldPosition.xyz;

    fragNormal =
        mat3(transpose(inverse(modelData.model))) * inNormal;

    fragUV = inUV;
}
