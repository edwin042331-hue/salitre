// Serial MLS-MPM solver. Slow and simple by design: it is the specification the GPU kernels are
// tested against, so it favours being obviously correct over being fast.
#pragma once

#include <array>
#include <vector>

#include "core/types.hpp"

namespace salitre {

struct Sym2 {
    float xx, xy, yy;
};

// Spectral decomposition of a symmetric 2x2 matrix without trigonometry. `c` and `s` are the cosine
// and sine of twice the rotation angle, which is all that reconstruction needs.
struct Eigen2 {
    float e1, e2;
    float c, s;
};

Eigen2 eigen(const Sym2& m);
Sym2 compose(const Eigen2& frame, float f1, float f2);

// Quadratic B-spline weights for an offset fx in [0.5, 1.5) from the first stencil node.
std::array<float, 3> splineWeights(float fx);

// Fraction of the spline centred at signed distance `d` (whole cells) from a wall that lies inside.
float wallCoverage(int d);

struct ConstitutiveResult {
    ParticleStrain strain;  // after the plastic return mapping
    Sym2 tau;               // Kirchhoff stress over rest density
};

// `grad` is the row-major velocity gradient; `volumeRatio` is only used by water.
ConstitutiveResult updateMaterial(const SimParams& p, Material m, const ParticleStrain& old,
                                  const std::array<float, 4>& grad, float volumeRatio);

struct GridNode {
    double px = 0, py = 0, mass = 0, count = 0;
    float vx = 0, vy = 0;
};

class ReferenceSolver {
  public:
    ReferenceSolver(SimParams params, ParticleSet particles);

    void step(std::uint32_t count = 1);

    // The three stages of a step, exposed so that tests can look at conservation between them.
    void particlesToGrid();
    void updateGrid();
    void gridToParticles();

    SimParams& params() { return params_; }
    const ParticleSet& particles() const { return particles_; }
    const std::vector<GridNode>& grid() const { return grid_; }

  private:
    GridNode& node(int i, int j) { return grid_[static_cast<std::size_t>(j) * params_.nx + i]; }

    SimParams params_;
    ParticleSet particles_;
    std::vector<GridNode> grid_;
};

}  // namespace salitre
