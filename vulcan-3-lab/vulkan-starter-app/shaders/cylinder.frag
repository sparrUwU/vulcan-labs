#version 450

layout(location = 0) in vec3 fragPosition;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec2 fragUV;

layout(location = 0) out vec4 outColor;

// Данные освещения и материала
layout(set = 0, binding = 0, std140) uniform SceneData {
    vec4 lightDirection;
    vec4 lightColor;
    vec4 ambientColor;
    vec4 materialColor;
    vec4 specularColor;
    vec4 cameraPosition;
    vec4 parameters;
} scene;

// Текстура
layout(set = 0, binding = 1) uniform sampler2D textureSampler;

void main() {
    vec3 N = normalize(fragNormal);
    vec3 L = normalize(scene.lightDirection.xyz);
    vec3 V = normalize(scene.cameraPosition.xyz - fragPosition);

    // Получаем цвет материала из текстуры
    vec3 material = texture(textureSampler, fragUV).rgb;

    // Ambient
    vec3 ambient = scene.ambientColor.rgb * material;

    // Diffuse
    vec3 light = scene.lightColor.rgb;
    float diffuseFactor = max(dot(N, L), 0.0);
    vec3 diffuse = diffuseFactor * light * material;

    // Blinn-Phong specular
    vec3 H = normalize(L + V);
    float specularFactor = 0.0;

    if (diffuseFactor > 0.0) {
        specularFactor = pow(
            max(dot(N, H), 0.0),
            scene.parameters.x
        );
    }

    vec3 specular =
        specularFactor * scene.specularColor.rgb * light;

    vec3 result = ambient + diffuse + specular;

    outColor = vec4(result, 1.0);
}