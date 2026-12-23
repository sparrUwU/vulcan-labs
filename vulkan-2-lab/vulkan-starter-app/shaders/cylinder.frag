#version 450

layout(location = 0) in vec3 fragPosition;
layout(location = 1) in vec3 fragNormal;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0, std140) uniform SceneData {
    vec4 lightDirection;
    vec4 lightColor;
    vec4 ambientColor;
    vec4 materialColor;
    vec4 specularColor;
    vec4 cameraPosition;
    vec4 parameters;
} scene;

void main() {
    vec3 N = normalize(fragNormal);
    vec3 L = normalize(scene.lightDirection.xyz);
    vec3 V = normalize(scene.cameraPosition.xyz - fragPosition);

    vec3 material = scene.materialColor.rgb;
    vec3 ambient = scene.ambientColor.rgb * material;
    vec3 light = scene.lightColor.rgb;

    float diffuseFactor = max(dot(N, L), 0.0);
    vec3 diffuse = diffuseFactor * light * material;

    vec3 H = normalize(L + V);
    float shininess = scene.parameters.x;

    float specularFactor = pow(
        max(dot(N, H), 0.0),
        shininess
    );

    vec3 specular = specularFactor * light * scene.specularColor.rgb;

    vec3 result = ambient + diffuse + specular;
    outColor = vec4(result, 1.0);
}
