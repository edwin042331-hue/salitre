// Water, pass 1: additive splats into an offscreen field. r = thickness, g = thickness * foam.

struct View {
    origin: vec2f, extent: vec2f,
    viewport: vec2f, radius: f32, mode: u32,
    speedScale: f32, waterStiffness: f32, time: f32, pad: f32,
}
struct Motion { pos: vec2f, vel: vec2f, affine: vec4f }

@group(0) @binding(0) var<uniform> view: View;
@group(0) @binding(1) var<storage, read> motion: array<Motion>;
@group(0) @binding(2) var<storage, read> tags: array<u32>;

// Splat radius in units of view.radius. Wide enough to close the gaps between particles; the field is
// then divided by its mean inside a full tank, so 1 means deep water and 0.5 a flat free surface.
const SPREAD = 4.6;
const NORMALISE = 12.0 / (3.14159265 * SPREAD * SPREAD);

struct Splat {
    @builtin(position) clip: vec4f,
    @location(0) corner: vec2f,
    @location(1) @interpolate(flat) foam: f32,
}

@vertex
fn vertexMain(@builtin(vertex_index) v: u32, @builtin(instance_index) n: u32) -> Splat {
    var out: Splat;
    if ((tags[n] & 0xFFu) != 0u) {
        out.clip = vec4f(2.0, 2.0, 0.0, 1.0);
        return out;
    }
    let corner = vec2f(f32(v & 1u), f32(v >> 1u)) * 2.0 - 1.0;
    let p = motion[n];
    let uv = (p.pos + corner * view.radius * SPREAD - view.origin) / view.extent;
    out.clip = vec4f(uv * 2.0 - 1.0, 0.0, 1.0);
    out.corner = corner;
    // Spray: fast particles whose neighbourhood is being stretched or sheared.
    let stir = length(p.affine) * 0.012;
    let fast = length(p.vel) * view.speedScale;
    out.foam = smoothstep(0.25, 1.1, fast) * 0.6 + smoothstep(0.6, 2.4, stir) * 0.7;
    return out;
}

@fragment
fn fragmentMain(in: Splat) -> @location(0) vec4f {
    let r2 = dot(in.corner, in.corner);
    if (r2 > 1.0) {
        discard;
    }
    let k = NORMALISE * (1.0 - r2) * (1.0 - r2);
    return vec4f(k, k * in.foam, 0.0, k);
}
