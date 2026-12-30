#version 300 es
// Makes the whole screen a little more colorful and contrasty (loaded by hyprland.lua).
precision highp float;

const float SATURATION = 0.18;   // lifts every color evenly        (0 = off)
const float VIBRANCE   = 0.35;   // lifts dull colors more than bright ones (0 = off)
const float CONTRAST   = 0.30;   // darker darks, brighter brights  (0 = off, 1 = very strong)

in vec2 v_texcoord;
uniform sampler2D tex;
out vec4 fragColor;

void main() {
    vec4 pix = texture(tex, v_texcoord);
    vec3 c = pix.rgb;
    c = mix(c, c * c * (3.0 - 2.0 * c), CONTRAST); // an S-curve: pure black and white stay as they are
    float gray = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float colorful = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    float boost = 1.0 + SATURATION + VIBRANCE * (1.0 - colorful);
    fragColor = vec4(clamp(mix(vec3(gray), c, boost), 0.0, 1.0), pix.a);
}
