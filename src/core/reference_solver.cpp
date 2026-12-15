#include "core/reference_solver.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace salitre {
namespace {

float massOf(const SimParams& p, Material material) {
    switch (material) {
        case Material::Water: return p.waterMass;
        case Material::Sand: return p.sandMass;
        case Material::Snow: return p.snowMass;
    }
    return 1.0f;
}

// b' = (I + dt C) b (I + dt C)^T
Sym2 pushForward(const ParticleStrain& b, const std::array<float, 4>& grad, float dt) {
    const float f00 = 1.0f + dt * grad[0], f01 = dt * grad[1];
    const float f10 = dt * grad[2], f11 = 1.0f + dt * grad[3];
    const float t00 = f00 * b.bxx + f01 * b.bxy, t01 = f00 * b.bxy + f01 * b.byy;
    const float t10 = f10 * b.bxx + f11 * b.bxy, t11 = f10 * b.bxy + f11 * b.byy;
    return {t00 * f00 + t01 * f01, t00 * f10 + t01 * f11, t10 * f10 + t11 * f11};
}

ConstitutiveResult water(const SimParams& p, const std::array<float, 4>& grad, float j) {
    j = std::clamp(j, 0.6f, 2.0f);
    // Negative pressure would glue droplets together and trigger the tensile instability.
    const float pressure =
        std::max(0.0f, p.waterStiffness * (std::pow(j, -p.waterGamma) - 1.0f));
    const float nu = j * p.waterViscosity;
    const float divergence = 0.5f * (grad[0] + grad[3]);
    return {{1.0f, 0.0f, 1.0f, j},
            {-j * pressure + 2.0f * nu * (grad[0] - divergence), nu * (grad[1] + grad[2]),
             -j * pressure + 2.0f * nu * (grad[3] - divergence)}};
}

// Drucker-Prager on Hencky strain (Klar et al. 2016) with the volume correction of
// Tampubolon et al. 2017, which stops sand from gaining volume every time it separates.
ConstitutiveResult sand(const SimParams& p, const Sym2& trial, float correction) {
    const Eigen2 f = eigen(trial);
    float h1 = 0.5f * std::log(std::max(f.e1, 1.0e-4f)) + 0.5f * correction;
    float h2 = 0.5f * std::log(std::max(f.e2, 1.0e-4f)) + 0.5f * correction;
    const float trace = h1 + h2;
    if (trace >= 0.0f) return {{1.0f, 0.0f, 1.0f, trace}, {0.0f, 0.0f, 0.0f}};

    const float deviator = 0.5f * (h1 - h2);
    const float norm = std::sqrt(2.0f) * std::abs(deviator);
    const float excess =
        norm + (p.sandLambda + p.sandMu) / p.sandMu * trace * p.sandAlpha;
    if (excess > 0.0f) {
        const float kept = deviator * std::max(0.0f, 1.0f - excess / norm);
        h1 = 0.5f * trace + kept;
        h2 = 0.5f * trace - kept;
    }
    const Sym2 b = compose(f, std::exp(2.0f * h1), std::exp(2.0f * h2));
    const float bulk = p.sandLambda * trace;
    const Sym2 tau = compose(f, 2.0f * p.sandMu * h1 + bulk, 2.0f * p.sandMu * h2 + bulk);
    return {{b.xx, b.xy, b.yy, 0.0f}, tau};
}

// Fixed corotated elasticity with clamped stretches and hardening (Stomakhin et al. 2013).
ConstitutiveResult snow(const SimParams& p, const Sym2& trial, float jp) {
    const Eigen2 f = eigen(trial);
    const float s1 = std::sqrt(std::max(f.e1, 1.0e-8f)), s2 = std::sqrt(std::max(f.e2, 1.0e-8f));
    const float c1 = std::clamp(s1, p.snowMinStretch, p.snowMaxStretch);
    const float c2 = std::clamp(s2, p.snowMinStretch, p.snowMaxStretch);
    const float plastic = std::clamp(jp * (s1 * s2) / (c1 * c2), 0.2f, 4.0f);

    const float h = std::min(std::exp(p.snowHardening * (1.0f - plastic)), p.snowMaxHardening);
    const float j = c1 * c2;
    const float bulk = h * p.snowLambda * (j - 1.0f) * j;
    const Sym2 tau = compose(f, 2.0f * h * p.snowMu * (c1 - 1.0f) * c1 + bulk,
                             2.0f * h * p.snowMu * (c2 - 1.0f) * c2 + bulk);
    const Sym2 b = compose(f, c1 * c1, c2 * c2);
    return {{b.xx, b.xy, b.yy, plastic}, tau};
}

// Non-penetration with Coulomb friction on one axis. `inward` points away from the wall.
void collide(float& normal, float& tangent, float inward, float friction) {
    const float approach = -normal * inward;
    if (approach <= 0.0f) return;
    normal = 0.0f;
    const float limit = friction * approach;
    tangent -= std::clamp(tangent, -limit, limit);
}

}  // namespace

Eigen2 eigen(const Sym2& m) {
    const float mean = 0.5f * (m.xx + m.yy), half = 0.5f * (m.xx - m.yy);
    const float r = std::sqrt(half * half + m.xy * m.xy);
    if (r < 1.0e-12f) return {mean, mean, 1.0f, 0.0f};
    return {mean + r, mean - r, half / r, m.xy / r};
}

Sym2 compose(const Eigen2& f, float f1, float f2) {
    const float mean = 0.5f * (f1 + f2), half = 0.5f * (f1 - f2);
    return {mean + half * f.c, half * f.s, mean - half * f.c};
}

std::array<float, 3> splineWeights(float fx) {
    const float a = 1.5f - fx, b = fx - 1.0f, c = fx - 0.5f;
    return {0.5f * a * a, 0.75f - b * b, 0.5f * c * c};
}

float wallCoverage(int d) {
    if (d <= -2) return 0.0f;
    if (d == -1) return 1.0f / 48.0f;
    if (d == 0) return 0.5f;
    if (d == 1) return 47.0f / 48.0f;
    return 1.0f;
}

ConstitutiveResult updateMaterial(const SimParams& p, Material m, const ParticleStrain& old,
                                  const std::array<float, 4>& grad, float volumeRatio) {
    if (m == Material::Water) return water(p, grad, volumeRatio);
    const Sym2 trial = pushForward(old, grad, p.dt);
    return m == Material::Sand ? sand(p, trial, old.state) : snow(p, trial, old.state);
}

ReferenceSolver::ReferenceSolver(SimParams params, ParticleSet particles)
    : params_(params),
      particles_(std::move(particles)),
      grid_(static_cast<std::size_t>(params.nx) * params.ny) {}

void ReferenceSolver::step(std::uint32_t count) {
    for (std::uint32_t n = 0; n < count; ++n) {
        particlesToGrid();
        updateGrid();
        gridToParticles();
    }
}

void ReferenceSolver::particlesToGrid() {
    std::fill(grid_.begin(), grid_.end(), GridNode{});
    for (std::size_t n = 0; n < particles_.size(); ++n) {
        const ParticleMotion& q = particles_.motion[n];
        const float mass = massOf(params_, materialOf(particles_.tag[n]));
        const int bi = static_cast<int>(q.x - 0.5f), bj = static_cast<int>(q.y - 0.5f);
        const float fx = q.x - static_cast<float>(bi), fy = q.y - static_cast<float>(bj);
        const auto wx = splineWeights(fx), wy = splineWeights(fy);
        for (int j = 0; j < 3; ++j) {
            for (int i = 0; i < 3; ++i) {
                const float dx = static_cast<float>(i) - fx, dy = static_cast<float>(j) - fy;
                const float w = wx[i] * wy[j];
                GridNode& g = node(bi + i, bj + j);
                g.px += static_cast<double>(w * mass * (q.vx + q.a00 * dx + q.a01 * dy));
                g.py += static_cast<double>(w * mass * (q.vy + q.a10 * dx + q.a11 * dy));
                g.mass += static_cast<double>(w * mass);
                g.count += static_cast<double>(w);
            }
        }
    }
}

void ReferenceSolver::updateGrid() {
    const SimParams& p = params_;
    const int right = static_cast<int>(p.nx - 1 - kWall), top = static_cast<int>(p.ny - 1 - kWall);
    const int wall = static_cast<int>(kWall);
    for (int j = 0; j < static_cast<int>(p.ny); ++j) {
        for (int i = 0; i < static_cast<int>(p.nx); ++i) {
            GridNode& g = node(i, j);
            if (g.mass <= 0.0) continue;
            float vx = static_cast<float>(g.px / g.mass);
            float vy = static_cast<float>(g.py / g.mass) - p.dt * p.gravity;

            const float rx = static_cast<float>(i) - p.pointerX;
            const float ry = static_cast<float>(j) - p.pointerY;
            const float d2 = rx * rx + ry * ry;
            if (p.pointerStrength > 0.0f && d2 < p.pointerRadius * p.pointerRadius) {
                const float falloff = 1.0f - d2 / (p.pointerRadius * p.pointerRadius);
                const float blend = 1.0f - std::exp(-p.pointerStrength * p.dt * falloff);
                vx += blend * (p.pointerVx - vx);
                vy += blend * (p.pointerVy - vy);
            }

            if (i <= wall) collide(vx, vy, 1.0f, p.wallFriction);
            if (i >= right) collide(vx, vy, -1.0f, p.wallFriction);
            if (j <= wall) collide(vy, vx, 1.0f, p.wallFriction);
            if (j >= top) collide(vy, vx, -1.0f, p.wallFriction);
            g.vx = vx;
            g.vy = vy;
        }
    }
}

void ReferenceSolver::gridToParticles() {
    const SimParams& p = params_;
    const int wall = static_cast<int>(kWall);
    const float lo = static_cast<float>(kWall);
    const float hiX = static_cast<float>(p.nx - 1 - kWall);
    const float hiY = static_cast<float>(p.ny - 1 - kWall);
    for (std::size_t n = 0; n < particles_.size(); ++n) {
        ParticleMotion& q = particles_.motion[n];
        const int bi = static_cast<int>(q.x - 0.5f), bj = static_cast<int>(q.y - 0.5f);
        const float fx = q.x - static_cast<float>(bi), fy = q.y - static_cast<float>(bj);
        const auto wx = splineWeights(fx), wy = splineWeights(fy);

        float vx = 0, vy = 0, count = 0, coverage = 0;
        std::array<float, 4> grad{};
        for (int j = 0; j < 3; ++j) {
            for (int i = 0; i < 3; ++i) {
                const float dx = static_cast<float>(i) - fx, dy = static_cast<float>(j) - fy;
                const float w = wx[i] * wy[j];
                const GridNode& g = node(bi + i, bj + j);
                vx += w * g.vx;
                vy += w * g.vy;
                grad[0] += 4.0f * w * g.vx * dx;
                grad[1] += 4.0f * w * g.vx * dy;
                grad[2] += 4.0f * w * g.vy * dx;
                grad[3] += 4.0f * w * g.vy * dy;
                count += w * static_cast<float>(g.count);
                // A node next to a wall only collects mass from one side. Dividing by the
                // fraction of its spline that is inside makes a full cell read as full.
                coverage += w *
                            wallCoverage(std::min(bi + i - wall, static_cast<int>(p.nx) - 1 - wall - bi - i)) *
                            wallCoverage(std::min(bj + j - wall, static_cast<int>(p.ny) - 1 - wall - bj - j));
            }
        }

        // `count` was gathered at the old position; the continuity equation moves it to the new one.
        const float volumeRatio = p.particlesPerCell * coverage / std::max(count, 1.0e-6f) *
                                  (1.0f + p.dt * (grad[0] + grad[3]));
        const auto material = materialOf(particles_.tag[n]);
        const ConstitutiveResult r =
            updateMaterial(p, material, particles_.strain[n], grad, volumeRatio);
        particles_.strain[n] = r.strain;

        const float speed = std::sqrt(vx * vx + vy * vy);
        if (speed > p.maxSpeed) {
            vx *= p.maxSpeed / speed;
            vy *= p.maxSpeed / speed;
        }
        const float k = 4.0f * p.dt;
        q = {std::clamp(q.x + p.dt * vx, lo, hiX),
             std::clamp(q.y + p.dt * vy, lo, hiY),
             vx,
             vy,
             grad[0] - k * r.tau.xx,
             grad[1] - k * r.tau.xy,
             grad[2] - k * r.tau.xy,
             grad[3] - k * r.tau.yy};
    }
}

}  // namespace salitre
