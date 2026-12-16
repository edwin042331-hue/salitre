// Prepended to every simulation kernel. Mirrors src/core/types.hpp; units are cells and seconds.

struct Params {
    nx: u32, ny: u32, particleCount: u32, particlesPerCell: f32,
    dt: f32, gravity: f32, wallFriction: f32, maxSpeed: f32,
    waterStiffness: f32, waterGamma: f32, waterViscosity: f32, waterMass: f32,
    sandLambda: f32, sandMu: f32, sandAlpha: f32, sandMass: f32,
    snowLambda: f32, snowMu: f32, snowHardening: f32, snowMass: f32,
    snowMinStretch: f32, snowMaxStretch: f32, snowMaxHardening: f32, snowPad: f32,
    pointer: vec2f, pointerRadius: f32, pointerStrength: f32,
    pointerVelocity: vec2f, pointerPad: vec2f,
}

@group(0) @binding(0) var<uniform> params: Params;

struct Motion {
    pos: vec2f,
    vel: vec2f,
    affine: vec4f,  // row-major C - 4 dt tau/rho0
}

const WALL = 3;
const WATER = 0u;
const SAND = 1u;
const SNOW = 2u;

fn splineWeights(fx: vec2f) -> array<vec2f, 3> {
    let a = 1.5 - fx;
    let b = fx - 1.0;
    let c = fx - 0.5;
    return array<vec2f, 3>(0.5 * a * a, 0.75 - b * b, 0.5 * c * c);
}

// Cell contributions are stored by stencil entry, not by cell: neighbouring invocations then touch
// consecutive addresses, and the hardware can merge their accesses.
fn cellSlot(cell: u32, entry: u32) -> u32 {
    return entry * params.nx * params.ny + cell;
}

// Index of the cell that owns the 3x3 stencil of a particle: its lower left node.
fn stencilCell(pos: vec2f) -> u32 {
    let base = vec2u(pos - 0.5);
    return base.y * params.nx + base.x;
}
