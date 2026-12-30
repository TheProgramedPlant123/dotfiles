#version 150
// The ASCII band. Ahead of it is the old wallpaper, behind it the new one.
// Change the numbers here and restart wallswipe (start.sh) to try them.
uniform sampler2D from_pic, to_pic, glyphs;
uniform vec2  res;      // screen size
uniform vec2  cell;     // size of one character
uniform float count;    // how many characters, dark to bright
uniform float BAND;     // height of the band, part of the screen (set in wallswipe.c)
uniform float p;        // 0 = old wallpaper, 1 = new wallpaper
uniform float dir;      // +1 the band rises, -1 it falls
in vec2 uv;             // 0,0 = top left
out vec4 color;

const float CRUMB = 0.34;  // how raggedly the picture breaks up and heals

float hash(vec2 v) {
    vec3 q = fract(vec3(v.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

void main() {
    vec2  px  = uv * res;
    vec2  c   = floor(px / cell);
    vec2  mid = (c + 0.5) * cell;
    float band  = BAND * res.y;
    float front = res.y + cell.y - p * (res.y + band + 2.0 * cell.y);
    float u = ((dir > 0.0 ? mid.y : res.y - mid.y) - front) / band; // 0 front .. 1 back
    float h = hash(c);

    float born = CRUMB * h, gone = 1.0 - CRUMB * hash(c + 71.0);
    vec3 a = texture(from_pic, uv).rgb, b = texture(to_pic, uv).rgb;
    if (u <= born) { color = vec4(a, 1.0); return; }
    if (u >= gone) { color = vec4(b, 1.0); return; }

    // the average colour of the picture under this character
    vec2  at  = clamp(mid / res, 0.0, 1.0);
    float lod = log2(cell.x);
    float t   = smoothstep(0.38, 0.62, u + (h - 0.5) * 0.22);
    vec3  avg = mix(textureLod(from_pic, at, lod).rgb, textureLod(to_pic, at, lod).rgb, t);
    float lum = dot(avg, vec3(0.2126, 0.7152, 0.0722));

    // brighter picture = denser character; fresh ones flicker as the band moves
    float level = pow(lum, 0.62);
    float fresh = 1.0 - smoothstep(0.0, 0.16, u - born);
    float old   = smoothstep(gone - 0.14, gone, u);
    level += (hash(c + floor(p * 90.0) * 7.0) - 0.5) * 0.7 * max(fresh, old * 0.6);
    float n = clamp(floor(level * count), 1.0, count - 1.0);
    vec2  in_cell = fract(px / cell);
    float ink = texture(glyphs, vec2((n + in_cell.x) / count, in_cell.y)).r;

    float top = max(max(avg.r, avg.g), max(avg.b, 0.02));
    vec3  lit = avg / top * mix(0.42, 1.0, pow(top, 0.7));
    lit = mix(lit, vec3(1.0), fresh * 0.45);           // a spark as it breaks up
    vec3  paper = mix(avg * 0.16, a, fresh * fresh);   // the picture sinks away...
    paper = mix(paper, b, old * old);                  // ...and the new one comes up
    color = vec4(mix(paper, lit, ink * (1.0 - old * old * 0.8)), 1.0);
}
