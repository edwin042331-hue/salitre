#include "core/scenes.hpp"

#include <cmath>

namespace salitre {
namespace {

// Stratified jitter from an integer hash: no lattice artefacts, no dependency on <random>, whose
// distributions are allowed to differ between standard libraries.
float jitter(std::uint32_t i, std::uint32_t j, std::uint32_t salt) {
    std::uint32_t h = i * 0x9E3779B1u ^ j * 0x85EBCA77u ^ salt * 0xC2B2AE3Du;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h = (h ^ (h >> 12)) * 0x297A2D39u;
    h ^= h >> 15;
    return static_cast<float>(h >> 8) * 0x1.0p-24f;
}

template <typename Inside>
void fill(const TankConfig& tank, float x0, float y0, float x1, float y1, Material m, float vx,
          float vy, ParticleSet& out, Inside inside) {
    const float spacing = 1.0f / std::sqrt(tank.particlesPerCell);
    const float toCells = 1.0f / tank.cellSize();
    const auto columns = static_cast<std::uint32_t>((x1 - x0) / spacing);
    const auto rows = static_cast<std::uint32_t>((y1 - y0) / spacing);
    for (std::uint32_t j = 0; j < rows; ++j) {
        for (std::uint32_t i = 0; i < columns; ++i) {
            const float u = 0.5f + 0.5f * (jitter(i, j, 1) - 0.5f);
            const float v = 0.5f + 0.5f * (jitter(i, j, 2) - 0.5f);
            const float x = x0 + (static_cast<float>(i) + u) * spacing;
            const float y = y0 + (static_cast<float>(j) + v) * spacing;
            if (inside(x, y)) out.add(x, y, vx * toCells, vy * toCells, m);
        }
    }
}

}  // namespace

void fillBox(const TankConfig& tank, const Box& box, Material m, float vx, float vy,
             ParticleSet& out) {
    const float w = static_cast<float>(tank.nx - 1 - 2 * kWall);
    const float h = static_cast<float>(tank.ny - 1 - 2 * kWall);
    const float o = static_cast<float>(kWall);
    fill(tank, o + box.x0 * w, o + box.y0 * h, o + box.x1 * w, o + box.y1 * h, m, vx, vy, out,
         [](float, float) { return true; });
}

void fillDisc(const TankConfig& tank, float cx, float cy, float radius, Material m, float vx,
              float vy, ParticleSet& out) {
    const float w = static_cast<float>(tank.nx - 1 - 2 * kWall);
    const float h = static_cast<float>(tank.ny - 1 - 2 * kWall);
    const float o = static_cast<float>(kWall);
    const float x = o + cx * w, y = o + cy * h, r = radius * h;
    fill(tank, x - r, y - r, x + r, y + r, m, vx, vy, out, [=](float px, float py) {
        return (px - x) * (px - x) + (py - y) * (py - y) < r * r;
    });
}

Scene makeScene(SceneId id, std::uint32_t ny) {
    Scene s;
    s.tank.ny = ny;
    s.tank.nx = (ny - 1 - 2 * kWall) * 16 / 9 + 1 + 2 * kWall;
    ParticleSet& out = s.particles;
    switch (id) {
        case SceneId::DamBreak:
            fillBox(s.tank, {0.0f, 0.0f, 0.34f, 0.82f}, Material::Water, 0, 0, out);
            fillBox(s.tank, {0.34f, 0.0f, 1.0f, 0.07f}, Material::Water, 0, 0, out);
            break;
        case SceneId::SandColumn:
            s.tank.wallFriction = 0.6f;
            fillBox(s.tank, {0.40f, 0.0f, 0.60f, 0.85f}, Material::Sand, 0, 0, out);
            break;
        case SceneId::SnowImpact:
            s.tank.wallFriction = 0.5f;
            fillBox(s.tank, {0.0f, 0.0f, 1.0f, 0.12f}, Material::Snow, 0, 0, out);
            fillDisc(s.tank, 0.28f, 0.55f, 0.17f, Material::Snow, 6.0f, 0.5f, out);
            fillDisc(s.tank, 0.72f, 0.62f, 0.20f, Material::Snow, -6.0f, 0.0f, out);
            break;
        case SceneId::Mixed:
            s.tank.wallFriction = 0.25f;
            fillBox(s.tank, {0.0f, 0.0f, 0.24f, 0.78f}, Material::Water, 0, 0, out);
            fillBox(s.tank, {0.46f, 0.0f, 0.64f, 0.42f}, Material::Sand, 0, 0, out);
            fillDisc(s.tank, 0.80f, 0.72f, 0.17f, Material::Snow, -2.0f, 0.0f, out);
            break;
    }
    return s;
}

std::string_view sceneName(SceneId id) {
    switch (id) {
        case SceneId::DamBreak: return "dam-break";
        case SceneId::SandColumn: return "sand-column";
        case SceneId::SnowImpact: return "snow-impact";
        case SceneId::Mixed: return "mixed";
    }
    return "unknown";
}

}  // namespace salitre
