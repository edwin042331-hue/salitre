@group(0) @binding(0) var<storage, read_write> grid: array<vec4i>;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x < arrayLength(&grid)) {
        grid[id.x] = vec4i(0);
    }
}
