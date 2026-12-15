// Momentum to velocity, external forces and walls. Works in place: the node goes in as fixed-point
// integers and comes out as the bits of vec4f(velocity, count, 0), which is what G2P reads.

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read_write> grid: array<vec4i>;

// Non-penetration with Coulomb friction on one axis. Returns (normal, tangent).
fn collide(normal: f32, tangent: f32, inward: f32) -> vec2f {
    let approach = -normal * inward;
    if (approach <= 0.0) {
        return vec2f(normal, tangent);
    }
    let limit = params.wallFriction * approach;
    return vec2f(0.0, tangent - clamp(tangent, -limit, limit));
}

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x >= params.nx * params.ny) {
        return;
    }
    let raw = grid[id.x];
    if (raw.z <= 0) {
        grid[id.x] = vec4i(0);
        return;
    }
    var v = vec2f(raw.xy) / (f32(raw.z) * params.dt);
    v.y -= params.dt * params.gravity;

    let node = vec2i(vec2u(id.x % params.nx, id.x / params.nx));
    let r = vec2f(node) - params.pointer;
    let reach = params.pointerRadius * params.pointerRadius;
    if (params.pointerStrength > 0.0 && dot(r, r) < reach) {
        let falloff = 1.0 - dot(r, r) / reach;
        v = mix(v, params.pointerVelocity, 1.0 - exp(-params.pointerStrength * params.dt * falloff));
    }

    let far = vec2i(vec2u(params.nx, params.ny)) - 1 - WALL;
    if (node.x <= WALL) { v = collide(v.x, v.y, 1.0); }
    if (node.x >= far.x) { v = collide(v.x, v.y, -1.0); }
    if (node.y <= WALL) { v = collide(v.y, v.x, 1.0).yx; }
    if (node.y >= far.y) { v = collide(v.y, v.x, -1.0).yx; }

    grid[id.x] = bitcast<vec4i>(vec4f(v, f32(raw.w) / FIXED, 0.0));
}
