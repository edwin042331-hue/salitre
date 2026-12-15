// Water, pass 2: turn the thickness field into a lit surface over the backdrop.

struct View {
    origin: vec2f, extent: vec2f,
    viewport: vec2f, radius: f32, mode: u32,
    speedScale: f32, waterStiffness: f32, time: f32, pad: f32,
}

@group(0) @binding(0) var<uniform> view: View;
@group(0) @binding(1) var field: texture_2d<f32>;
@group(0) @binding(2) var linear: sampler;

struct Screen {
    @builtin(position) clip: vec4f,
    @location(0) uv: vec2f,
}

@vertex
fn vertexMain(@builtin(vertex_index) v: u32) -> Screen {
    let p = vec2f(f32((v << 1u) & 2u), f32(v & 2u));
    return Screen(vec4f(p * 2.0 - 1.0, 0.0, 1.0), vec2f(p.x, 1.0 - p.y));
}

fn backdrop(uv: vec2f) -> vec3f {
    let glow = exp(-3.2 * distance(uv, vec2f(0.5, 0.18)));
    // A gradient this dark bands in 8 bits without half a level of noise.
    let noise = fract(52.9829189 * fract(dot(uv * view.viewport, vec2f(0.06711056, 0.00583715))));
    return mix(vec3f(0.018, 0.026, 0.042), vec3f(0.043, 0.066, 0.098), glow) + (noise - 0.5) / 255.0;
}

fn thickness(uv: vec2f) -> f32 {
    return textureSampleLevel(field, linear, uv, 0.0).r;
}

@fragment
fn fragmentMain(in: Screen) -> @location(0) vec4f {
    let base = backdrop(in.uv);
    if (view.mode != 0u) {
        return vec4f(base, 1.0);
    }
    let texel = textureSampleLevel(field, linear, in.uv, 0.0).rg;
    let d = texel.r;
    let body = smoothstep(0.11, 0.17, d);
    if (body <= 0.0) {
        return vec4f(base, 1.0);
    }

    let px = 3.0 / view.viewport;
    let slope = vec2f(thickness(in.uv + vec2f(px.x, 0.0)) - thickness(in.uv - vec2f(px.x, 0.0)),
                      thickness(in.uv - vec2f(0.0, px.y)) - thickness(in.uv + vec2f(0.0, px.y)));
    // Flat in the interior, steep at the free surface.
    let edge = 1.0 - smoothstep(0.35, 0.85, d);
    let normal = normalize(vec3f(-slope * (0.15 + 5.5 * edge), 1.0));
    let light = normalize(vec3f(-0.35, 0.75, 0.55));
    let diffuse = max(dot(normal, light), 0.0);
    let specular = pow(max(dot(normal, normalize(light + vec3f(0.0, 0.0, 1.0))), 0.0), 60.0);

    let depth = clamp(in.uv.y, 0.0, 1.0);
    let shallow = vec3f(0.12, 0.55, 0.66);
    let deep = vec3f(0.015, 0.13, 0.27);
    var color = mix(shallow, deep, smoothstep(0.15, 1.0, depth)) * (0.55 + 0.6 * diffuse);
    color += vec3f(0.35, 0.75, 0.8) * edge * 0.35;
    color += vec3f(0.9, 0.97, 1.0) * specular * edge * 0.8;

    let foam = clamp(texel.g / max(d, 1.0e-3), 0.0, 1.0);
    color = mix(color, vec3f(0.86, 0.94, 0.96), foam * (0.35 + 0.5 * edge));
    return vec4f(mix(base, color, body), 1.0);
}
