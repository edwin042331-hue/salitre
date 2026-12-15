#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "check.hpp"
#include "core/reference_solver.hpp"
#include "core/scenes.hpp"

using namespace salitre;

namespace {

struct Totals {
    double mass = 0, px = 0, py = 0, angular = 0;
};

double massOf(const SimParams& p, Material m) {
    return m == Material::Water ? p.waterMass : m == Material::Sand ? p.sandMass : p.snowMass;
}

Totals particleTotals(const ReferenceSolver& s, const SimParams& p) {
    Totals t;
    for (std::size_t n = 0; n < s.particles().size(); ++n) {
        const ParticleMotion& q = s.particles().motion[n];
        const double m = massOf(p, materialOf(s.particles().tag[n]));
        t.mass += m;
        t.px += m * q.vx;
        t.py += m * q.vy;
        // The affine matrix carries the spin of the particle itself; 1/4 is the spline's inertia.
        t.angular += m * (q.x * q.vy - q.y * q.vx + 0.25 * (q.a10 - q.a01));
    }
    return t;
}

Totals gridTotals(const ReferenceSolver& s, const SimParams& p) {
    Totals t;
    for (std::uint32_t j = 0; j < p.ny; ++j) {
        for (std::uint32_t i = 0; i < p.nx; ++i) {
            const GridNode& g = s.grid()[j * p.nx + i];
            t.mass += g.mass;
            t.px += g.px;
            t.py += g.py;
            t.angular += i * g.py - j * g.px;
        }
    }
    return t;
}

TankConfig smallTank() {
    TankConfig tank;
    tank.nx = 96;
    tank.ny = 54;
    return tank;
}

bool healthy(const ReferenceSolver& s, const SimParams& p) {
    return std::all_of(s.particles().motion.begin(), s.particles().motion.end(),
                       [&](const ParticleMotion& q) {
                           return std::isfinite(q.vx) && std::isfinite(q.vy) && q.x >= kWall &&
                                  q.y >= kWall && q.x <= p.nx - 1 - kWall && q.y <= p.ny - 1 - kWall;
                       });
}

double meanHeight(const ReferenceSolver& s) {
    double sum = 0;
    for (const auto& q : s.particles().motion) sum += q.y - kWall;
    return sum / static_cast<double>(s.particles().size());
}

// Height of the pile in each column of cells, from the highest particle of columns holding enough.
std::vector<double> profile(const ReferenceSolver& s, const SimParams& p) {
    std::vector<double> top(p.nx, 0.0);
    for (const auto& q : s.particles().motion) {
        auto& t = top[static_cast<std::size_t>(q.x)];
        t = std::max(t, static_cast<double>(q.y - kWall));
    }
    return top;
}

}  // namespace

TEST_CASE("spline: weights are a partition of unity centred on the particle") {
    for (float fx = 0.5f; fx < 1.5f; fx += 0.01f) {
        const auto w = splineWeights(fx);
        CHECK_NEAR(w[0] + w[1] + w[2], 1.0, 1e-6);
        CHECK_NEAR(w[1] + 2.0f * w[2], fx, 1e-6);
        const double second = w[0] * fx * fx + w[1] * (1 - fx) * (1 - fx) + w[2] * (2 - fx) * (2 - fx);
        CHECK_NEAR(second, 0.25, 1e-6);
    }
}

TEST_CASE("eigen: reconstruction returns the original matrix") {
    for (const Sym2 m : {Sym2{1, 0, 1}, Sym2{2, 0.5f, 1}, Sym2{0.3f, -0.2f, 0.9f},
                         Sym2{1.0f, 1.0e-4f, 1.0f}, Sym2{4, 0, 0.25f}}) {
        const Eigen2 f = eigen(m);
        const Sym2 r = compose(f, f.e1, f.e2);
        CHECK(f.e1 >= f.e2);
        CHECK_NEAR(r.xx, m.xx, 1e-6);
        CHECK_NEAR(r.xy, m.xy, 1e-6);
        CHECK_NEAR(r.yy, m.yy, 1e-6);
    }
}

TEST_CASE("materials: no stress at rest, resistance to compression") {
    const SimParams p = makeParams(smallTank(), 1);
    for (const Material m : {Material::Water, Material::Sand, Material::Snow}) {
        const ParticleStrain rest{1, 0, 1, m == Material::Sand ? 0.0f : 1.0f};
        const auto still = updateMaterial(p, m, rest, {0, 0, 0, 0}, 1.0f);
        CHECK_NEAR(still.tau.xx, 0.0, 1e-3);
        CHECK_NEAR(still.tau.yy, 0.0, 1e-3);
        const float rate = -0.01f / p.dt;
        const auto pressed = updateMaterial(p, m, rest, {rate, 0, 0, rate}, 0.98f);
        CHECK(pressed.tau.xx < 0.0f);
        CHECK(pressed.tau.yy < 0.0f);
    }
}

TEST_CASE("sand: stress never leaves the Drucker-Prager cone") {
    const SimParams p = makeParams(smallTank(), 1);
    for (float shear = -0.2f; shear <= 0.2f; shear += 0.02f) {
        const auto r = updateMaterial(p, Material::Sand, {1, 0, 1, 0},
                                      {-0.02f / p.dt, shear / p.dt, 0, -0.03f / p.dt}, 1.0f);
        const Eigen2 f = eigen(r.tau);
        const double deviator = (f.e1 - f.e2) / std::numbers::sqrt2;
        const double trace = f.e1 + f.e2;
        // Yield in stress space: |dev tau| + alpha tr(tau) <= 0, with tr(tau) = 2(lambda+mu) tr(eps)
        CHECK(deviator + p.sandAlpha * trace <= 1e-3 * std::abs(trace));
    }
}

TEST_CASE("snow: compression beyond the limit is permanent and hardens") {
    const SimParams p = makeParams(smallTank(), 1);
    const auto r =
        updateMaterial(p, Material::Snow, {1, 0, 1, 1}, {0, 0, 0, -0.10f / p.dt}, 1.0f);
    CHECK_NEAR(r.strain.state, 0.90 / 0.975, 1e-4);
    CHECK_NEAR(std::sqrt(r.strain.byy), 0.975, 1e-5);
}

TEST_CASE("transfer: P2G conserves mass, linear and angular momentum") {
    Scene scene = makeScene(SceneId::Mixed, 54);
    const SimParams p = makeParams(scene.tank, static_cast<std::uint32_t>(scene.particles.size()));
    ReferenceSolver s(p, std::move(scene.particles));
    s.step(200);
    // Stress is symmetric, so it must not change the angular momentum of the affine part either.
    const Totals before = particleTotals(s, p);
    s.particlesToGrid();
    const Totals after = gridTotals(s, p);
    CHECK_NEAR(after.mass, before.mass, 1e-5 * before.mass);
    const double scale = before.mass * 100.0;
    CHECK_NEAR(after.px, before.px, 1e-6 * scale);
    CHECK_NEAR(after.py, before.py, 1e-6 * scale);
    CHECK_NEAR(after.angular, before.angular, 1e-6 * scale * p.nx);
}

TEST_CASE("free fall: the centre of mass follows gravity exactly") {
    TankConfig tank = smallTank();
    ParticleSet set;
    fillDisc(tank, 0.5f, 0.7f, 0.12f, Material::Snow, 1.0f, 0.0f, set);
    const SimParams p = makeParams(tank, static_cast<std::uint32_t>(set.size()));
    ReferenceSolver s(p, std::move(set));
    const double y0 = meanHeight(s);
    const std::uint32_t steps = stepsFor(p, 0.35f);
    s.step(steps);
    // Symplectic Euler: y(n) = y0 - g dt^2 n(n+1)/2
    const double fall = p.gravity * static_cast<double>(p.dt) * p.dt * steps * (steps + 1.0) / 2.0;
    CHECK_NEAR(y0 - meanHeight(s), fall, 2e-3 * fall);
}

TEST_CASE("rotation: a spinning snowball keeps its angular momentum") {
    TankConfig tank = smallTank();
    tank.gravity = 0.0f;
    ParticleSet set;
    fillDisc(tank, 0.5f, 0.5f, 0.25f, Material::Snow, 0, 0, set);
    const SimParams p = makeParams(tank, static_cast<std::uint32_t>(set.size()));
    const float omega = 1.0f, cx = 0.5f * (p.nx - 1), cy = 0.5f * (p.ny - 1);
    for (auto& q : set.motion) {
        q.vx = -omega * (q.y - cy);
        q.vy = omega * (q.x - cx);
        q.a01 = -omega;
        q.a10 = omega;
    }
    ReferenceSolver s(p, std::move(set));
    const double before = particleTotals(s, p).angular;
    s.step(500);
    CHECK_NEAR(particleTotals(s, p).angular / before, 1.0, 2e-3);
}

TEST_CASE("water: a still tank settles to hydrostatic pressure") {
    TankConfig tank = smallTank();
    ParticleSet set;
    fillBox(tank, {0, 0, 1, 0.6f}, Material::Water, 0, 0, set);
    const SimParams p = makeParams(tank, static_cast<std::uint32_t>(set.size()));
    ReferenceSolver s(p, std::move(set));
    const double initial = meanHeight(s);
    s.step(stepsFor(p, 6.0f));
    CHECK(healthy(s, p));
    CHECK_NEAR(meanHeight(s) / initial, 1.0, 0.05);

    // Average pressure over a horizontal band against rho g (H - y).
    double top = 0;
    for (const auto& q : s.particles().motion) top = std::max(top, static_cast<double>(q.y));
    for (const double fraction : {0.25, 0.5}) {
        const double y = kWall + fraction * (top - kWall);
        double sum = 0;
        int count = 0;
        for (std::size_t n = 0; n < s.particles().size(); ++n) {
            if (std::abs(s.particles().motion[n].y - y) > 1.5) continue;
            const double j = s.particles().strain[n].state;
            sum += std::max(0.0, p.waterStiffness * (std::pow(j, -p.waterGamma) - 1.0));
            ++count;
        }
        const double expected = p.gravity * (top - y);
        CHECK_NEAR(sum / count / expected, 1.0, 0.12);
    }
}

TEST_CASE("water: a dam-break front stays below the Ritter speed") {
    TankConfig tank = smallTank();
    ParticleSet set;
    fillBox(tank, {0, 0, 0.25f, 0.6f}, Material::Water, 0, 0, set);
    const SimParams p = makeParams(tank, static_cast<std::uint32_t>(set.size()));
    const double h = 0.6 * (tank.ny - 1 - 2 * kWall);
    ReferenceSolver s(p, std::move(set));
    const auto front = [&] {
        double x = 0;
        for (const auto& q : s.particles().motion) x = std::max(x, static_cast<double>(q.x));
        return x;
    };
    s.step(stepsFor(p, 0.35f));
    const double x0 = front();
    s.step(stepsFor(p, 0.15f));
    const double speed = (front() - x0) / 0.15 / std::sqrt(p.gravity * h);
    // Shallow-water theory gives 2 for an inviscid dry bed; anything above 1 is inertial flow.
    CHECK(speed > 1.0);
    CHECK(speed < 2.0);
}

TEST_CASE("sand: a column collapses into a pile that holds a slope, water does not") {
    const auto slopeOf = [](Material m) {
        TankConfig tank = smallTank();
        tank.wallFriction = 0.6f;
        ParticleSet set;
        fillBox(tank, {0.40f, 0, 0.60f, 0.55f}, m, 0, 0, set);
        const SimParams p = makeParams(tank, static_cast<std::uint32_t>(set.size()));
        ReferenceSolver s(p, std::move(set));
        s.step(stepsFor(p, 5.0f));
        CHECK(healthy(s, p));
        const auto top = profile(s, p);
        const std::size_t mid = p.nx / 2;
        return (*std::max_element(top.begin() + mid - 6, top.begin() + mid + 6) -
                0.5 * (top[mid - 20] + top[mid + 20])) / 20.0;
    };
    const double sand = std::atan(slopeOf(Material::Sand)) * 180.0 / std::numbers::pi;
    const double water = std::atan(slopeOf(Material::Water)) * 180.0 / std::numbers::pi;
    std::printf("    slope: sand %.1f deg, water %.1f deg\n", sand, water);
    CHECK(sand > 12.0);
    CHECK(sand < 36.0);
    CHECK(std::abs(water) < 4.0);
}

TEST_CASE("scenes: every preset stays finite and inside the tank") {
    for (std::uint32_t id = 0; id < kSceneCount; ++id) {
        Scene scene = makeScene(static_cast<SceneId>(id), 54);
        const SimParams p =
            makeParams(scene.tank, static_cast<std::uint32_t>(scene.particles.size()));
        CHECK(p.particleCount > 500);
        ReferenceSolver s(p, std::move(scene.particles));
        s.step(stepsFor(p, 2.0f));
        CHECK(healthy(s, p));
    }
}

int main(int argc, char** argv) { return check::run(argc > 1 ? argv[1] : ""); }
