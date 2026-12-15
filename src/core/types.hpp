// Data layout shared by the CPU reference solver and the WebGPU backend.
//
// Everything below is expressed in grid units: one cell is the unit of length, so dx == 1 and
// every 1/dx factor of the MPM literature disappears. Time stays in seconds. Elastic moduli are
// stored divided by the rest density, i.e. as squared wave speeds in (cells/s)^2, which also
// removes particle volume from the transfer equations.
#pragma once

#include <cstdint>
#include <vector>

namespace salitre {

enum class Material : std::uint32_t { Water = 0, Sand = 1, Snow = 2 };

// A particle tag keeps the material in its low byte and a random shade for the renderer above it.
// The shade has to travel with the particle because its index is not stable once buffers are sorted.
inline constexpr Material materialOf(std::uint32_t tag) { return static_cast<Material>(tag & 0xFFu); }

// Read by P2G and written by G2P. Keeping the 32 hot bytes together means the scatter kernel never
// has to load the strain state.
struct ParticleMotion {
    float x, y;
    float vx, vy;
    // Row-major matrix A = C - 4 dt tau/rho0: APIC velocity gradient and MLS stress already fused.
    float a00, a01, a10, a11;
};
static_assert(sizeof(ParticleMotion) == 32);

// Only G2P touches this. For isotropic materials the stress depends on F only through
// b = F F^T, so three numbers replace the usual four and no SVD is ever needed.
struct ParticleStrain {
    float bxx, bxy, byy;
    // Water: volume ratio J. Sand: volume correction. Snow: plastic volume ratio Jp.
    float state;
};
static_assert(sizeof(ParticleStrain) == 16);

struct ParticleSet {
    std::vector<ParticleMotion> motion;
    std::vector<ParticleStrain> strain;
    std::vector<std::uint32_t> tag;

    std::size_t size() const { return motion.size(); }
    void add(float x, float y, float vx, float vy, Material m);
};

// Mirrors `struct Params` in shaders/common.wgsl. Field order is part of the GPU ABI.
struct alignas(16) SimParams {
    std::uint32_t nx, ny, particleCount;
    float particlesPerCell;

    float dt;            // s
    float gravity;       // cells/s^2, positive pulls towards -y
    float wallFriction;  // Coulomb coefficient at the domain walls
    float maxSpeed;      // cells/s, keeps particles inside the CFL bound

    float waterStiffness, waterGamma, waterViscosity, waterMass;
    float sandLambda, sandMu, sandAlpha, sandMass;
    float snowLambda, snowMu, snowHardening, snowMass;
    float snowMinStretch, snowMaxStretch, snowMaxHardening, snowPad;

    float pointerX, pointerY, pointerRadius, pointerStrength;
    float pointerVx, pointerVy, pointerPad0, pointerPad1;
};
static_assert(sizeof(SimParams) == 128);

// Distance in cells between the edge of the grid and the solid walls. The quadratic B-spline
// stencil of a particle touching the wall needs the extra nodes behind it.
inline constexpr std::uint32_t kWall = 3;

}  // namespace salitre
