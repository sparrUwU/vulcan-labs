#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;

layout(set = 0, binding = 2, std140) uniform ModelData {
    mat4 mvp;
    mat4 lightMvp;
    mat4 model;
    vec4 materialColor;
    vec4 materialParams;
} modelData;

layout(location = 0) out vec3 fragPosition;
layout(location = 1) out vec3 fragNormal;
layout(location = 2) out vec2 fragUV;
layout(location = 3) out vec4 fragLightSpacePosition;
layout(location = 4) out vec3 fragMaterialColor;
layout(location = 5) flat out float fragUseTexture;

void main() {
    vec4 worldPosition =
        modelData.model * vec4(inPosition, 1.0);

    gl_Position =
        modelData.mvp * vec4(inPosition, 1.0);

    fragPosition = worldPosition.xyz;

    fragNormal =
        mat3(transpose(inverse(modelData.model))) * inNormal;

    fragUV = inUV;

    fragLightSpacePosition =
        modelData.lightMvp * vec4(inPosition, 1.0);
        
    fragMaterialColor = modelData.materialColor.rgb;
    fragUseTexture = modelData.materialParams.x;
}
