#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inColor;
layout(location = 0) out vec3 vColor;

layout(std140, set = 0, binding = 0) uniform CameraBlock {
    mat4 mvp;
} camera;

void main() {
    vColor = inColor;
    gl_Position = camera.mvp * vec4(inPosition, 1.0);
}
