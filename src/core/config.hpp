// Physical description of a tank and its conversion to the grid units used by the solvers.
#pragma once

#include "core/types.hpp"

namespace salitre {

struct TankConfig {
    std::uint32_t nx = 256;
    std::uint32_t ny = 144;
    float heightMeters = 4.0f;
    float gravity = 9.81f;  // m/s^2
    float particlesPerCell = 4.0f;
    float wallFriction = 0.0f;

    // Wave speeds in m/s. They are lower than in nature on purpose: an explicit integrator pays for
    // stiffness with time steps. Staying near ten times the flow speed keeps water within a few
    // percent of incompressible.
    float waterSoundSpeed = 30.0f;
    float sandWaveSpeed = 26.0f;
    float snowWaveSpeed = 13.0f;

    float sandFrictionDegrees = 34.0f;
    float waterKinematicViscosity = 1.0e-3f;  // m^2/s

    float cfl = 0.32f;

    float cellSize() const { return heightMeters / static_cast<float>(ny - 2 * kWall); }
};

SimParams makeParams(const TankConfig& tank, std::uint32_t particleCount);

// Number of fixed-size steps that advance the simulation by `seconds`.
std::uint32_t stepsFor(const SimParams& params, float seconds);

}  // namespace salitre
