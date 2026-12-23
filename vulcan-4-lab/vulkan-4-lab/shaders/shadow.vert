#version 450

layout(location = 0) in vec3 inPosition;

layout(set = 0, binding = 2, std140) uniform ModelData {
    mat4 mvp;
    mat4 lightMvp;
    mat4 model;
} modelData;

void main() {
    gl_Position = modelData.lightMvp * vec4(inPosition, 1.0);
}
