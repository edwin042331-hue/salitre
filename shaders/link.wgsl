// Builds the cell lists once for the initial condition. From then on G2P rebuilds them.

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> motion: array<Motion>;
@group(0) @binding(2) var<storage, read_write> heads: array<atomic<u32>>;
@group(0) @binding(3) var<storage, read_write> next: array<u32>;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x < params.particleCount) {
        next[id.x] = atomicExchange(&heads[stencilCell(motion[id.x].pos, params.nx)], id.x + 1u);
    }
}
