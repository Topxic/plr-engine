#version 450

layout(location = 0) in vec3 vColor;
layout(location = 0) out vec4 outColor;

// Members are filled from the PropertySystem by name.
layout(std140, set = 0, binding = 1) uniform Params {
    vec3 tint;
    float brightness;
};

void main() {
    outColor = vec4(vColor * tint * brightness, 1.0);
}
