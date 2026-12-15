// Initial conditions. Deterministic, so a scene is the same on every machine and on both solvers.
#pragma once

#include <string_view>

#include "core/config.hpp"

namespace salitre {

enum class SceneId : std::uint32_t { DamBreak = 0, SandColumn = 1, SnowImpact = 2, Mixed = 3 };
inline constexpr std::uint32_t kSceneCount = 4;

struct Scene {
    TankConfig tank;
    ParticleSet particles;
};

// Rectangle given as fractions of the space between walls, origin at the bottom left.
struct Box {
    float x0, y0, x1, y1;
};

void fillBox(const TankConfig& tank, const Box& box, Material m, float vx, float vy,
             ParticleSet& out);
void fillDisc(const TankConfig& tank, float cx, float cy, float radius, Material m, float vx,
              float vy, ParticleSet& out);

// `ny` sets the resolution; the space between walls is always 16:9 and four metres tall.
Scene makeScene(SceneId id, std::uint32_t ny);
std::string_view sceneName(SceneId id);

}  // namespace salitre
