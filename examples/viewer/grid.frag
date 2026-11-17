#version 450

layout(location = 0) in vec3 vWorld;
layout(location = 0) out vec4 outColor;

layout(std140, set = 0, binding = 0) uniform GridBlock {
    mat4 viewProj;
    vec4 cameraPos; // xyz: eye, w: quad radius = fade distance
} grid;

// Anti-aliased line coverage (0..1) for lines every `spacing` units; ~1 pixel wide.
float lines(vec2 p, float spacing, out float pixelsPerCell) {
    const vec2 cell = p / spacing;
    const vec2 d = fwidth(cell);
    pixelsPerCell = 1.0 / max(max(d.x, d.y), 1e-6);
    const vec2 g = abs(fract(cell - 0.5) - 0.5) / d;
    return 1.0 - min(min(g.x, g.y), 1.0);
}

void main() {
    float minorPx, majorPx;
    float minor = lines(vWorld.xy, 1.0, minorPx);
    float major = lines(vWorld.xy, 10.0, majorPx);
    // Fade a level out once its cells get too small on screen (avoids moire at grazing angles).
    minor *= smoothstep(4.0, 12.0, minorPx);
    major *= smoothstep(4.0, 12.0, majorPx);

    vec3 color = vec3(0.45);
    float alpha = max(minor * 0.35, major * 0.7);

    // Axis lines: x axis (y = 0) red, y axis (x = 0) green.
    const vec2 d = fwidth(vWorld.xy);
    const float onX = 1.0 - min(abs(vWorld.y) / d.y, 1.0);
    const float onY = 1.0 - min(abs(vWorld.x) / d.x, 1.0);
    if (onX > 0.0) { color = mix(color, vec3(0.9, 0.2, 0.2), onX); alpha = max(alpha, onX); }
    if (onY > 0.0) { color = mix(color, vec3(0.2, 0.9, 0.2), onY); alpha = max(alpha, onY); }

    // Fade with distance so the edge of the quad is never visible.
    const float dist = length(vWorld - grid.cameraPos.xyz);
    alpha *= 1.0 - smoothstep(0.3 * grid.cameraPos.w, grid.cameraPos.w, dist);
    if (alpha <= 0.001) discard;
    outColor = vec4(color, alpha);
}
