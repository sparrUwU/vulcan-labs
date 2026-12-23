#version 450

layout(location = 0) in vec3 fragPosition;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec2 fragUV;
layout(location = 3) in vec4 fragLightSpacePosition;
layout(location = 4) in vec3 fragMaterialColor;
layout(location = 5) flat in float fragUseTexture;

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

layout(set = 0, binding = 1) uniform sampler2D textureSampler;
layout(set = 0, binding = 3) uniform sampler2DShadow shadowMap;

float calculateShadow() {
    vec3 projected =
        fragLightSpacePosition.xyz / fragLightSpacePosition.w;

    vec2 uv = projected.xy * 0.5 + 0.5;

    if (uv.x < 0.0 || uv.x > 1.0 ||
        uv.y < 0.0 || uv.y > 1.0 ||
        projected.z < 0.0 || projected.z > 1.0) {
        return 1.0;
    }

    return texture(
        shadowMap,
        vec3(uv, projected.z - 0.0015)
    );
}

void main() {
    vec3 N = normalize(fragNormal);
    vec3 L = normalize(scene.lightDirection.xyz);
    vec3 V = normalize(scene.cameraPosition.xyz - fragPosition);

    vec3 material;

    if (fragUseTexture > 0.5) {
        material = texture(textureSampler, fragUV).rgb;
    }
    else {
        material = fragMaterialColor;
    }
    
    vec3 ambient = scene.ambientColor.rgb * material;

    vec3 light = scene.lightColor.rgb;
    float diffuseFactor = max(dot(N, L), 0.0);
    vec3 diffuse = diffuseFactor * light * material;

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

    float shadow = calculateShadow();

    vec3 result =
        ambient + shadow * (diffuse + specular);

    outColor = vec4(result, 1.0);
}