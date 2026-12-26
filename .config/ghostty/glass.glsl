// Clear "liquid glass" edge for the terminal, to match the top bar:
// rounded corners, a thin line of light on the rim, a little shade inside it.
const float RADIUS = 18.0;   // how round the corners are
const float RIM    = 0.85;   // strength of the line of light (0 = off)
const float SHADE  = 1.0;    // strength of the shade inside the edge (0 = off)

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec4 term = texture(iChannel0, fragCoord / iResolution.xy);

    // distance to the edge (inwards) and which way the edge faces
    vec2 p = fragCoord - iResolution.xy * 0.5;
    vec2 q = abs(p) - (iResolution.xy * 0.5 - RADIUS);
    vec2 o = max(q, 0.0);
    float far = length(o);
    float d = RADIUS - far - min(max(q.x, q.y), 0.0);
    vec2 n = far > 0.001 ? o / far : (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    n *= sign(p);

    // shade just inside the rim, stronger at the bottom
    float shade = exp(-pow((d - 5.0) / 4.0, 2.0)) * (0.10 + 0.16 * max(n.y, 0.0)) * SHADE;
    term.rgb *= 1.0 - shade;
    term.a += (1.0 - term.a) * shade;

    // light from the upper left; it leaves again at the lower right
    float facing = dot(n, vec2(-0.45, -0.89));
    float glint = pow(max(facing, 0.0), 1.5) + 0.55 * pow(max(-facing, 0.0), 2.5) + 0.10;
    float shine = clamp(1.25 - abs(d - 0.9) / 0.9, 0.0, 1.0) * clamp(glint, 0.0, 1.0) * RIM;
    term = term * (1.0 - shine) + vec4(shine);

    fragColor = term * clamp(d + 0.5, 0.0, 1.0);   // cut the corners
}
