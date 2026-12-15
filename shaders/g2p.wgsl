// Gather velocities, advance positions, run the constitutive models and relink the particle to the
// list of its new cell. That exchange is the only atomic operation in a whole time step.

@group(0) @binding(0) var<uniform> params: Params;
@group(0) @binding(1) var<storage, read> grid: array<vec4f>;
@group(0) @binding(2) var<storage, read> tags: array<u32>;
@group(0) @binding(3) var<storage, read_write> motion: array<Motion>;
@group(0) @binding(4) var<storage, read_write> strain: array<vec4f>;  // b.xx, b.xy, b.yy, state
@group(0) @binding(5) var<storage, read_write> heads: array<atomic<u32>>;  // particle + 1, 0 = empty
@group(0) @binding(6) var<storage, read_write> next: array<u32>;

// Symmetric 2x2 eigenproblem: e1, e2, cos(2 theta), sin(2 theta). No trigonometry, no SVD.
fn eigen(m: vec3f) -> vec4f {
    let mean = 0.5 * (m.x + m.z);
    let diff = 0.5 * (m.x - m.z);
    let r = sqrt(diff * diff + m.y * m.y);
    if (r < 1.0e-12) {
        return vec4f(mean, mean, 1.0, 0.0);
    }
    return vec4f(mean + r, mean - r, diff / r, m.y / r);
}

fn compose(frame: vec4f, f: vec2f) -> vec3f {
    let mean = 0.5 * (f.x + f.y);
    let diff = 0.5 * (f.x - f.y);
    return vec3f(mean + diff * frame.z, diff * frame.w, mean - diff * frame.z);
}

// Fraction of the spline of a node `d` cells from a wall that lies inside the tank.
fn wallCoverage(d: i32) -> f32 {
    if (d >= 2) { return 1.0; }
    if (d == 1) { return 47.0 / 48.0; }
    if (d == 0) { return 0.5; }
    if (d == -1) { return 1.0 / 48.0; }
    return 0.0;
}

struct Response {
    strain: vec4f,
    tau: vec3f,  // Kirchhoff stress over rest density: xx, xy, yy
}

fn water(grad: vec4f, volumeRatio: f32) -> Response {
    let j = clamp(volumeRatio, 0.6, 2.0);
    let pressure = max(0.0, params.waterStiffness * (pow(j, -params.waterGamma) - 1.0));
    let nu = j * params.waterViscosity;
    let divergence = 0.5 * (grad.x + grad.w);
    let shear = nu * vec3f(2.0 * (grad.x - divergence), grad.y + grad.z, 2.0 * (grad.w - divergence));
    return Response(vec4f(1.0, 0.0, 1.0, j), shear - j * pressure * vec3f(1.0, 0.0, 1.0));
}

// Drucker-Prager on Hencky strain, Klar et al. 2016; volume correction, Tampubolon et al. 2017.
fn sand(trial: vec3f, correction: f32) -> Response {
    let frame = eigen(trial);
    var h = 0.5 * log(max(frame.xy, vec2f(1.0e-4))) + 0.5 * correction;
    let trace = h.x + h.y;
    if (trace >= 0.0) {
        return Response(vec4f(1.0, 0.0, 1.0, trace), vec3f(0.0));
    }
    let deviator = 0.5 * (h.x - h.y);
    let norm = sqrt(2.0) * abs(deviator);
    let excess = norm + (params.sandLambda + params.sandMu) / params.sandMu * trace * params.sandAlpha;
    if (excess > 0.0) {
        let kept = deviator * max(0.0, 1.0 - excess / norm);
        h = 0.5 * trace + vec2f(kept, -kept);
    }
    let tau = compose(frame, 2.0 * params.sandMu * h + params.sandLambda * trace);
    return Response(vec4f(compose(frame, exp(2.0 * h)), 0.0), tau);
}

// Fixed corotated elasticity with clamped stretches and hardening, Stomakhin et al. 2013.
fn snow(trial: vec3f, jp: f32) -> Response {
    let frame = eigen(trial);
    let s = sqrt(max(frame.xy, vec2f(1.0e-8)));
    let c = clamp(s, vec2f(params.snowMinStretch), vec2f(params.snowMaxStretch));
    let j = c.x * c.y;
    let plastic = clamp(jp * (s.x * s.y) / j, 0.2, 4.0);
    let h = min(exp(params.snowHardening * (1.0 - plastic)), params.snowMaxHardening);
    let tau = compose(frame, h * (2.0 * params.snowMu * (c - 1.0) * c + params.snowLambda * (j - 1.0) * j));
    return Response(vec4f(compose(frame, c * c), plastic), tau);
}

// b' = (I + dt C) b (I + dt C)^T
fn pushForward(b: vec3f, grad: vec4f) -> vec3f {
    let f = vec4f(1.0, 0.0, 0.0, 1.0) + params.dt * grad;
    let t = vec4f(f.x * b.x + f.y * b.y, f.x * b.y + f.y * b.z,
                  f.z * b.x + f.w * b.y, f.z * b.y + f.w * b.z);
    return vec3f(dot(t.xy, f.xy), dot(t.xy, f.zw), dot(t.zw, f.zw));
}

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x >= params.particleCount) {
        return;
    }
    let pos = motion[id.x].pos;
    let base = vec2i(pos - 0.5);
    let fx = pos - vec2f(base);
    let w = splineWeights(fx);
    let far = vec2i(vec2u(params.nx, params.ny)) - 1 - WALL;

    var vel = vec2f(0.0);
    var grad = vec4f(0.0);
    var count = 0.0;
    var coverage = 0.0;
    for (var j = 0; j < 3; j++) {
        for (var i = 0; i < 3; i++) {
            let node = base + vec2i(i, j);
            let d = vec2f(vec2i(i, j)) - fx;
            let weight = w[i].x * w[j].y;
            let g = grid[node.y * i32(params.nx) + node.x];
            vel += weight * g.xy;
            grad += 4.0 * weight * vec4f(g.x * d, g.y * d);
            count += weight * g.z;
            let wall = min(node - WALL, far - node);
            coverage += weight * wallCoverage(wall.x) * wallCoverage(wall.y);
        }
    }

    let tag = tags[id.x] & 0xFFu;
    let old = strain[id.x];
    var response: Response;
    if (tag == WATER) {
        // The count was gathered at the old position; continuity carries it to the new one.
        let ratio = params.particlesPerCell * coverage / max(count, 1.0e-6)
            * (1.0 + params.dt * (grad.x + grad.w));
        response = water(grad, ratio);
    } else if (tag == SAND) {
        response = sand(pushForward(old.xyz, grad), old.w);
    } else {
        response = snow(pushForward(old.xyz, grad), old.w);
    }
    strain[id.x] = response.strain;

    let speed = length(vel);
    vel *= select(1.0, params.maxSpeed / speed, speed > params.maxSpeed);
    let moved = clamp(pos + params.dt * vel, vec2f(f32(WALL)), vec2f(far));
    motion[id.x] = Motion(moved, vel, grad - 4.0 * params.dt * response.tau.xyyz);
    next[id.x] = atomicExchange(&heads[stencilCell(moved, params.nx)], id.x + 1u);
}
