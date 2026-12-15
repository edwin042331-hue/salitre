// P2G, second half, fused with the grid update. A node collects its share from the nine cells whose
// stencils contain it, turns momentum into velocity and applies forces and walls.

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> cells: array<vec4f>;
@group(0) @binding(2) var<storage, read_write> grid: array<vec4f>;  // velocity, count, unused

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
    let node = vec2i(vec2u(id.x % params.nx, id.x / params.nx));
    var sum = vec4f(0.0);
    for (var k = 0; k < 9; k++) {
        let cell = node - vec2i(k % 3, k / 3);
        if (cell.x >= 0 && cell.y >= 0) {
            sum += cells[(cell.y * i32(params.nx) + cell.x) * 9 + k];
        }
    }
    if (sum.z <= 0.0) {
        grid[id.x] = vec4f(0.0);
        return;
    }
    var v = sum.xy / sum.z;
    v.y -= params.dt * params.gravity;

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

    grid[id.x] = vec4f(v, sum.w, 0.0);
}
