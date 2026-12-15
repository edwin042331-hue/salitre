// Sand and snow as shaded grains. In the diagnostic views every particle is drawn here.

struct View {
    origin: vec2f, extent: vec2f,
    viewport: vec2f, radius: f32, mode: u32,
    speedScale: f32, waterStiffness: f32, time: f32, pad: f32,
}
struct Motion { pos: vec2f, vel: vec2f, affine: vec4f }

@group(0) @binding(0) var<uniform> view: View;
@group(0) @binding(1) var<storage, read> motion: array<Motion>;
@group(0) @binding(2) var<storage, read> tags: array<u32>;
@group(0) @binding(3) var<storage, read> strain: array<vec4f>;

struct Grain {
    @builtin(position) clip: vec4f,
    @location(0) corner: vec2f,
    @location(1) @interpolate(flat) color: vec3f,
}

// Polynomial fit of the viridis colour map: perceptually uniform and readable in greyscale.
fn viridis(x: f32) -> vec3f {
    let t = clamp(x, 0.0, 1.0);
    let c0 = vec3f(0.2777273, 0.0054073, 0.3340998);
    let c1 = vec3f(0.1050930, 1.4046135, 1.3845902);
    let c2 = vec3f(-0.3308618, 0.2148476, 0.0950952);
    let c3 = vec3f(-4.6342305, -5.7991010, -19.3324410);
    let c4 = vec3f(6.2282699, 14.1799334, 56.6905526);
    let c5 = vec3f(4.7763850, -13.7451454, -65.3530326);
    let c6 = vec3f(-5.4354559, 4.6458526, 26.3124352);
    return c0 + t * (c1 + t * (c2 + t * (c3 + t * (c4 + t * (c5 + t * c6)))));
}

@vertex
fn vertexMain(@builtin(vertex_index) v: u32, @builtin(instance_index) n: u32) -> Grain {
    var out: Grain;
    let material = tags[n] & 0xFFu;
    if (view.mode == 0u && material == 0u) {
        out.clip = vec4f(2.0, 2.0, 0.0, 1.0);
        return out;
    }
    let shade = f32(tags[n] >> 8u) / 16777215.0;
    let p = motion[n];
    let speed = length(p.vel) * view.speedScale;

    var size = 1.15;
    if (view.mode == 1u) {
        out.color = viridis(speed);
    } else if (view.mode == 2u) {
        // Compression: density of the water, plastic volume of the snow, elastic volume of the sand.
        var squeeze = 1.0 - strain[n].w;
        if (material == 1u) {
            squeeze = 1.0 - sqrt(max(strain[n].x * strain[n].z - strain[n].y * strain[n].y, 0.0));
        }
        out.color = viridis(0.12 + 14.0 * squeeze);
    } else if (material == 1u) {
        let dry = mix(vec3f(0.62, 0.42, 0.22), vec3f(0.93, 0.76, 0.48), shade);
        out.color = dry * (0.82 + 0.25 * clamp(speed, 0.0, 1.0));
    } else {
        let packed = clamp((1.0 - strain[n].w) * 5.0, 0.0, 1.0);
        out.color = mix(vec3f(0.90, 0.95, 1.0), vec3f(0.62, 0.77, 0.92), packed) * (0.9 + 0.1 * shade);
        size = 1.5;
    }

    let corner = vec2f(f32(v & 1u), f32(v >> 1u)) * 2.0 - 1.0;
    let uv = (p.pos + corner * view.radius * size - view.origin) / view.extent;
    out.clip = vec4f(uv * 2.0 - 1.0, 0.0, 1.0);
    out.corner = corner;
    return out;
}

@fragment
fn fragmentMain(in: Grain) -> @location(0) vec4f {
    let r2 = dot(in.corner, in.corner);
    if (r2 > 1.0) {
        discard;
    }
    let relief = 0.86 + 0.14 * dot(in.corner, normalize(vec2f(-0.35, 0.75)));
    return vec4f(in.color * relief, 1.0 - smoothstep(0.75, 1.0, r2));
}
