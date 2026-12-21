#version 450
// Step 3 of docs/first-app.md: sample the computed texture.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

// Texture and sampler are separate bindings, as WGSL requires; combine them at the use site.
layout(set = 0, binding = 0) uniform texture2D pattern;
layout(set = 0, binding = 1) uniform sampler patternSampler;

void main() {
    outColor = texture(sampler2D(pattern, patternSampler), uv);
}
