#include "core/config.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace salitre {

void ParticleSet::add(float x, float y, float vx, float vy, Material m) {
    motion.push_back({x, y, vx, vy, 0.0f, 0.0f, 0.0f, 0.0f});
    const float state = m == Material::Sand ? 0.0f : 1.0f;
    strain.push_back({1.0f, 0.0f, 1.0f, state});
    const auto shade = static_cast<std::uint32_t>(tag.size()) * 0x9E3779B1u;
    tag.push_back((shade & 0xFFFFFF00u) | static_cast<std::uint32_t>(m));
}

SimParams makeParams(const TankConfig& tank, std::uint32_t particleCount) {
    const float toCells = 1.0f / tank.cellSize();
    const auto squaredSpeed = [&](float metersPerSecond) {
        const float c = metersPerSecond * toCells;
        return c * c;
    };

    SimParams p{};
    p.nx = tank.nx;
    p.ny = tank.ny;
    p.particleCount = particleCount;
    p.particlesPerCell = tank.particlesPerCell;
    p.gravity = tank.gravity * toCells;
    p.wallFriction = tank.wallFriction;

    // Tait equation of state: p/rho0 = c^2/gamma (J^-gamma - 1).
    p.waterGamma = 7.0f;
    p.waterStiffness = squaredSpeed(tank.waterSoundSpeed) / p.waterGamma;
    p.waterViscosity = tank.waterKinematicViscosity * toCells * toCells;
    p.waterMass = 1.0f;

    // Lame parameters from the P-wave speed, c^2 = lambda + 2 mu, for a given Poisson ratio.
    const auto lame = [](float c2, float poisson, float& lambda, float& mu) {
        lambda = c2 * poisson / (1.0f - poisson);
        mu = c2 * (1.0f - 2.0f * poisson) / (2.0f * (1.0f - poisson));
    };
    lame(squaredSpeed(tank.sandWaveSpeed), 0.3f, p.sandLambda, p.sandMu);
    const float sinPhi = std::sin(tank.sandFrictionDegrees * std::numbers::pi_v<float> / 180.0f);
    p.sandAlpha = std::sqrt(2.0f / 3.0f) * 2.0f * sinPhi / (3.0f - sinPhi);
    p.sandMass = 1.6f;

    lame(squaredSpeed(tank.snowWaveSpeed), 0.2f, p.snowLambda, p.snowMu);
    p.snowHardening = 10.0f;
    p.snowMass = 0.4f;
    p.snowMinStretch = 1.0f - 2.5e-2f;
    p.snowMaxStretch = 1.0f + 7.5e-3f;
    p.snowMaxHardening = 4.0f;

    // Hardened snow is sqrt(maxHardening) times faster than fresh snow.
    const float fastest = std::max({tank.waterSoundSpeed, tank.sandWaveSpeed,
                                    tank.snowWaveSpeed * std::sqrt(p.snowMaxHardening)});
    p.dt = tank.cfl / (fastest * toCells);
    p.maxSpeed = 0.5f / p.dt;
    return p;
}

std::uint32_t stepsFor(const SimParams& params, float seconds) {
    return std::max(1u, static_cast<std::uint32_t>(std::lround(seconds / params.dt)));
}

}  // namespace salitre
