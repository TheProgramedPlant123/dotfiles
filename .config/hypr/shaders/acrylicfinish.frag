#version 300 es
// Prism glass for the terminal. Replaces Hyprland's "acrylic" look (blur variant 8):
// what is behind the window bends near its edge and splits into the colors of the
// rainbow, like light through a prism. The middle is left alone: no blur, no tint.
// Its strength is set in hyprland.lua, under decoration.blur.acrylic:
//   refraction = how far the edge bends the picture, in pixels
//   bulb       = how far in from the edge it reaches, in pixels
//   aberration = how wide the rainbow is (0 = none, 0.25 = most)
// Made for Hyprland 0.57. Delete this file and restart Hyprland for its own look.
#define ALLOW_INCLUDES
#extension GL_ARB_shading_language_include : enable
precision highp float;

in vec2 v_texcoord;
uniform sampler2D tex;
uniform sampler2D sharpTex;

uniform int   acrylicEnabled;
uniform vec4  acrylicExtent;      // the window: x, y, width, height
uniform float acrylicRadius;
uniform float acrylicRefraction;
uniform float acrylicBulb;
uniform float acrylicAberration;
uniform float acrylicStrength;
uniform float noise;
uniform float brightness;

#include "defines.h"
#if USE_CM
uniform int sourceTF;
uniform int targetTF;
#include "CM.glsl"
#endif
#include "blurFinish.glsl"

layout(location = 0) out vec4 fragColor;

const int COLORS = 9;   // steps in the rainbow: more = smoother, and more work

vec4 prism() {
    vec4 clear = texture(sharpTex, v_texcoord);
    vec2 onePxX = dFdx(v_texcoord), onePxY = dFdy(v_texcoord);
    if (acrylicEnabled == 0)
        return clear;

    // how deep inside the edge we are, and which way that edge faces
    vec2  middle = acrylicExtent.xy + acrylicExtent.zw * 0.5;
    vec2  p = gl_FragCoord.xy - middle;
    float corner = max(acrylicRadius, acrylicBulb);   // the bend turns the corners smoothly
    corner = min(corner, min(acrylicExtent.z, acrylicExtent.w) * 0.5);
    vec2  q = abs(p) - (acrylicExtent.zw * 0.5 - corner);
    vec2  o = max(q, 0.0);
    float far = length(o);
    float depth = corner - far - min(max(q.x, q.y), 0.0);
    float t = 1.0 - clamp(depth / max(acrylicBulb, 1.0), 0.0, 1.0);
    if (t <= 0.0)
        return clear;
    vec2 facing = (far > 0.001 ? o / far : (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0))) * sign(p);

    // look further in the closer to the edge, so it never runs off the screen
    vec2 px = -facing * acrylicRefraction * t * t * clamp(acrylicStrength, 0.0, 1.0);
    vec2 bend = px.x * onePxX + px.y * onePxY;

    // each color bends a little differently: red least, blue most
    vec3 sum = vec3(0.0), weight = vec3(0.0);
    float alpha = 0.0;
    for (int i = 0; i < COLORS; i++) {
        float c = float(i) / float(COLORS - 1);
        vec3  w = max(vec3(1.0 - 2.0 * c, 1.0 - abs(2.0 * c - 1.0), 2.0 * c - 1.0), 0.0);
        vec4  s = texture(sharpTex, clamp(v_texcoord + bend * (1.0 + (c - 0.5) * 8.0 * acrylicAberration), 0.0, 1.0));
        sum += s.rgb * w;
        weight += w;
        alpha += s.a;
    }
    return vec4(sum / weight, alpha / float(COLORS));
}

void main() {
    fragColor = blurFinish(prism(), v_texcoord, noise, brightness
#if USE_CM
                           ,
                           sourceTF, targetTF, convertMatrix, srcTFRange, dstTFRange
#endif
    );
}
