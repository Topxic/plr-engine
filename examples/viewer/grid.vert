#version 450

// Infinite grid on the xy plane: a quad of radius `cameraPos.w` centered under the camera.
// The grid itself is computed per pixel from the world position, so it doesn't move with the quad.
layout(location = 0) in vec2 inCorner; // [-1, 1]^2
layout(location = 0) out vec3 vWorld;

layout(std140, set = 0, binding = 0) uniform GridBlock {
    mat4 viewProj;
    vec4 cameraPos; // xyz: eye, w: quad radius = fade distance
} grid;

void main() {
    vWorld = vec3(grid.cameraPos.xy + inCorner * grid.cameraPos.w, 0.0);
    gl_Position = grid.viewProj * vec4(vWorld, 1.0);
}
