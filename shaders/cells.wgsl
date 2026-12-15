// P2G, first half. Each cell walks the list of its particles and sums what they contribute to the
// nine nodes of the stencil they all share. Nobody else writes to this cell's slots, so there are no
// atomics, no fixed point, and nine writes per cell instead of thirty-six atomics per particle.

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> motion: array<Motion>;
@group(0) @binding(2) var<storage, read> tags: array<u32>;
@group(0) @binding(3) var<storage, read> next: array<u32>;
@group(0) @binding(4) var<storage, read_write> heads: array<u32>;
@group(0) @binding(5) var<storage, read_write> cells: array<vec4f>;  // momentum, mass, count

const CENTRE = 4u;  // its weight is never zero, so it tells whether the slots hold anything

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x >= params.nx * params.ny) {
        return;
    }
    let slot = id.x * 9u;
    var link = heads[id.x];
    if (link == 0u) {
        if (cells[slot + CENTRE].w != 0.0) {
            for (var k = 0u; k < 9u; k++) {
                cells[slot + k] = vec4f(0.0);
            }
        }
        return;
    }
    heads[id.x] = 0u;

    let base = vec2f(vec2u(id.x % params.nx, id.x / params.nx));
    var sum = array<vec4f, 9>();
    while (link != 0u) {
        let n = link - 1u;
        let p = motion[n];
        let tag = tags[n] & 0xFFu;
        let mass = select(select(params.snowMass, params.sandMass, tag == SAND),
                          params.waterMass, tag == WATER);
        let fx = p.pos - base;
        let w = splineWeights(fx);
        for (var k = 0u; k < 9u; k++) {
            let node = vec2u(k % 3u, k / 3u);
            let d = vec2f(node) - fx;
            let velocity = p.vel + vec2f(dot(p.affine.xy, d), dot(p.affine.zw, d));
            sum[k] += w[node.x].x * w[node.y].y * vec4f(mass * velocity, mass, 1.0);
        }
        link = next[n];
    }
    for (var k = 0u; k < 9u; k++) {
        cells[slot + k] = sum[k];
    }
}
