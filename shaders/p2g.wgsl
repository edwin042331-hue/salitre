// Scatter particle mass and momentum to the grid.
// Node layout: momentum.x, momentum.y, mass, particle count, all in fixed point.

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> motion: array<Motion>;
@group(0) @binding(2) var<storage, read> tags: array<u32>;
@group(0) @binding(3) var<storage, read_write> grid: array<atomic<i32>>;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x >= params.particleCount) {
        return;
    }
    let p = motion[id.x];
    let mass = select(select(params.snowMass, params.sandMass, (tags[id.x] & 0xFFu) == SAND),
                      params.waterMass, (tags[id.x] & 0xFFu) == WATER);

    let base = vec2i(p.pos - 0.5);
    let fx = p.pos - vec2f(base);
    let w = splineWeights(fx);

    for (var j = 0; j < 3; j++) {
        for (var i = 0; i < 3; i++) {
            let d = vec2f(vec2i(i, j)) - fx;
            let weight = w[i].x * w[j].y;
            let velocity = p.vel + vec2f(dot(p.affine.xy, d), dot(p.affine.zw, d));
            // round(), not a cast: truncation towards zero acts like drag on slow particles.
            let q = vec4i(round(FIXED * weight * vec4f(mass * params.dt * velocity, mass, 1.0)));
            let k = 4 * ((base.y + j) * i32(params.nx) + base.x + i);
            atomicAdd(&grid[k], q.x);
            atomicAdd(&grid[k + 1], q.y);
            atomicAdd(&grid[k + 2], q.z);
            atomicAdd(&grid[k + 3], q.w);
        }
    }
}
