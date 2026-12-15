// Browser application. JavaScript owns the widgets; scenes, pacing and every GPU command are here.
#include <emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/reference_solver.hpp"
#include "core/scenes.hpp"
#include "gpu/renderer.hpp"
#include "gpu/simulation.hpp"

// clang-format off
EM_JS(void, emitEvent, (const char* name, const char* json), {
    Module.onEvent(UTF8ToString(name), JSON.parse(UTF8ToString(json)));
});
// clang-format on

namespace salitre {
namespace {

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

template <typename... Args>
void emit(const char* name, const char* format, Args... args) {
    std::vector<char> json(static_cast<std::size_t>(std::snprintf(nullptr, 0, format, args...)) + 1);
    std::snprintf(json.data(), json.size(), format, args...);
    emitEvent(name, json.data());
}

void submit(const GpuContext& gpu, const wgpu::CommandEncoder& encoder) {
    const wgpu::CommandBuffer commands = encoder.Finish();
    gpu.queue.Submit(1, &commands);
}

void whenIdle(const GpuContext& gpu, std::function<void()> done) {
    gpu.queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
                                  [done](wgpu::QueueWorkDoneStatus, wgpu::StringView) { done(); });
}

struct Pointer {
    bool down = false;
    float x = 0, y = 0;  // fraction of the tank, origin at the bottom left
    float lastX = 0, lastY = 0;
    float vx = 0, vy = 0;  // cells per second, smoothed
};

class App {
  public:
    App(GpuContext gpu, const char* canvas)
        : gpu_(std::move(gpu)), pipelines_(gpu_), renderer_(gpu_, canvas) {}

    void load(SceneId id, std::uint32_t ny) {
        Scene scene = makeScene(id, ny);
        const auto count = static_cast<std::uint32_t>(scene.particles.size());
        auto next = std::make_unique<GpuSimulation>(
            gpu_, pipelines_, makeParams(scene.tank, count), scene.particles);
        renderer_.attach(*next);
        simulation_ = std::move(next);
        const SimParams& p = simulation_->params();
        emit("scene", "{\"particles\":%u,\"nx\":%u,\"ny\":%u,\"dt\":%g}", count, p.nx, p.ny, p.dt);
    }

    void frame(double now) {
        const double interval = std::clamp((now - lastFrame_) / 1000.0, 1.0e-3, 0.1);
        lastFrame_ = now;
        if (!simulation_) return;

        // Two frames in flight means the GPU is behind. Giving up simulation steps slows time down;
        // queueing more work would only add latency.
        if (inFlight_ >= 2) {
            stepBudget_ = std::max(1.0, stepBudget_ * 0.85);
            return;
        }
        stepBudget_ = std::min(stepBudget_ * 1.02 + 0.25, 1024.0);

        SimParams params = simulation_->params();
        applyPointer(params, static_cast<float>(interval));
        simulation_->setParams(params);

        std::uint32_t steps = 0;
        if (!paused_) {
            const double wanted = std::min(interval, 1.0 / 30.0) * speed_ / params.dt + carry_;
            steps = static_cast<std::uint32_t>(std::min(std::floor(wanted), stepBudget_));
            carry_ = wanted - std::floor(wanted);
        }
        const wgpu::CommandEncoder encoder = gpu_.device.CreateCommandEncoder();
        if (steps > 0) simulation_->encode(encoder, steps);
        renderer_.encode(encoder);
        submit(gpu_, encoder);
        ++inFlight_;
        whenIdle(gpu_, [this] { --inFlight_; });
        report(now, steps * static_cast<double>(params.dt));
    }

    void resize(std::uint32_t w, std::uint32_t h) { renderer_.resize(w, h); }
    void setMode(ViewMode mode) { renderer_.setMode(mode); }
    void setPaused(bool paused) { paused_ = paused; }
    void setSpeed(float speed) { speed_ = speed; }
    void setPointer(float x, float y, bool down) {
        if (down && !pointer_.down) {
            pointer_.lastX = x;
            pointer_.lastY = y;
            pointer_.vx = pointer_.vy = 0;
        }
        pointer_.x = x;
        pointer_.y = y;
        pointer_.down = down;
    }

    // Runs the same scene on both solvers and reports how far apart the particles end up.
    void compare(SceneId id, std::uint32_t ny, std::uint32_t steps) {
        Scene scene = makeScene(id, ny);
        const SimParams p =
            makeParams(scene.tank, static_cast<std::uint32_t>(scene.particles.size()));
        auto gpuSolver = std::make_shared<GpuSimulation>(gpu_, pipelines_, p, scene.particles);
        auto start = std::make_shared<std::vector<ParticleMotion>>(scene.particles.motion);
        auto reference = std::make_shared<ReferenceSolver>(p, std::move(scene.particles));
        reference->step(steps);

        const wgpu::CommandEncoder encoder = gpu_.device.CreateCommandEncoder();
        gpuSolver->encode(encoder, steps);
        submit(gpu_, encoder);
        gpuSolver->readback([=](std::vector<ParticleMotion> actual) {
            (void)gpuSolver;  // keeps the buffers alive until the copy has been read
            const auto& expected = reference->particles().motion;
            double sum = 0, worst = 0, travel = 0;
            bool finite = actual.size() == expected.size();
            for (std::size_t n = 0; finite && n < actual.size(); ++n) {
                const double d =
                    std::hypot(actual[n].x - expected[n].x, actual[n].y - expected[n].y);
                finite = std::isfinite(d);
                sum += d * d;
                worst = std::max(worst, d);
                travel += std::hypot(expected[n].x - (*start)[n].x, expected[n].y - (*start)[n].y);
            }
            const double count = std::max<double>(1.0, static_cast<double>(actual.size()));
            emit("compare",
                 "{\"scene\":\"%s\",\"particles\":%zu,\"steps\":%u,\"finite\":%s,"
                 "\"rms\":%.9g,\"max\":%.9g,\"travel\":%.9g}",
                 sceneName(id).data(), actual.size(), steps, finite ? "true" : "false",
                 finite ? std::sqrt(sum / count) : -1.0, finite ? worst : -1.0,
                 finite ? travel / count : -1.0);
        });
    }

    // Lets the flow develop, measures throughput untimed, then profiles kernels one by one.
    void bench(SceneId id, std::uint32_t ny, std::uint32_t warmup, std::uint32_t steps) {
        Scene scene = makeScene(id, ny);
        const SimParams p =
            makeParams(scene.tank, static_cast<std::uint32_t>(scene.particles.size()));
        auto sim = std::make_shared<GpuSimulation>(gpu_, pipelines_, p, scene.particles);
        runSteps(sim, warmup, [=, this] {
            const double begin = emscripten_get_now();
            runSteps(sim, steps, [=, this] {
                const double msPerStep = (emscripten_get_now() - begin) / steps;
                if (!gpu_.hasTimestamps) return emitBench(id, p, msPerStep, {});
                constexpr std::uint32_t kProfiled = 64;
                auto profiler = std::make_shared<Profiler>(gpu_, kProfiled * kKernelCount);
                const wgpu::CommandEncoder encoder = gpu_.device.CreateCommandEncoder();
                sim->encodeProfiled(encoder, kProfiled, *profiler);
                profiler->resolve(encoder);
                submit(gpu_, encoder);
                profiler->read([=, this](Profiler::Nanoseconds total) {
                    (void)profiler;
                    for (double& t : total) t /= 1.0e6 * kProfiled;
                    emitBench(id, p, msPerStep, total);
                });
            });
        });
    }

    const GpuContext& gpu() const { return gpu_; }

  private:
    void applyPointer(SimParams& p, float interval) {
        const float w = static_cast<float>(p.nx - 1 - 2 * kWall);
        const float h = static_cast<float>(p.ny - 1 - 2 * kWall);
        const float blend = 0.4f;
        pointer_.vx += blend * ((pointer_.x - pointer_.lastX) * w / interval - pointer_.vx);
        pointer_.vy += blend * ((pointer_.y - pointer_.lastY) * h / interval - pointer_.vy);
        pointer_.lastX = pointer_.x;
        pointer_.lastY = pointer_.y;
        p.pointerX = static_cast<float>(kWall) + pointer_.x * w;
        p.pointerY = static_cast<float>(kWall) + pointer_.y * h;
        p.pointerVx = pointer_.vx;
        p.pointerVy = pointer_.vy;
        p.pointerRadius = 0.11f * h;
        p.pointerStrength = pointer_.down ? 80.0f : 0.0f;
    }

    // Averages over whole reporting windows, so skipped frames count against both numbers.
    void report(double now, double simulated) {
        ++framesShown_;
        simulated_ += simulated;
        const double elapsed = now - lastReport_;
        if (elapsed < 500.0) return;
        emit("stats", "{\"fps\":%.1f,\"realtime\":%.3f}", framesShown_ * 1000.0 / elapsed,
             simulated_ * 1000.0 / elapsed);
        lastReport_ = now;
        framesShown_ = 0;
        simulated_ = 0;
    }

    // Splits long runs into submissions short enough not to trip the GPU watchdog.
    void runSteps(std::shared_ptr<GpuSimulation> sim, std::uint32_t steps,
                  std::function<void()> done) {
        if (steps == 0) return done();
        const std::uint32_t batch = std::min(steps, 64u);
        const wgpu::CommandEncoder encoder = gpu_.device.CreateCommandEncoder();
        sim->encode(encoder, batch);
        submit(gpu_, encoder);
        whenIdle(gpu_, [=, this] { runSteps(sim, steps - batch, done); });
    }

    void emitBench(SceneId id, const SimParams& p, double msPerStep, Profiler::Nanoseconds ms) {
        emit("bench",
             "{\"scene\":\"%s\",\"particles\":%u,\"nx\":%u,\"ny\":%u,\"dt\":%g,"
             "\"msPerStep\":%.5f,\"kernels\":{\"clear\":%.5f,\"p2g\":%.5f,\"grid\":%.5f,"
             "\"g2p\":%.5f}}",
             sceneName(id).data(), p.particleCount, p.nx, p.ny, p.dt, msPerStep, ms[0], ms[1],
             ms[2], ms[3]);
    }

    GpuContext gpu_;
    SimulationPipelines pipelines_;
    Renderer renderer_;
    std::unique_ptr<GpuSimulation> simulation_;
    Pointer pointer_;
    bool paused_ = false;
    float speed_ = 1.0f;
    double lastFrame_ = 0, carry_ = 0, stepBudget_ = 16;
    double lastReport_ = 0, simulated_ = 0;
    int framesShown_ = 0, inFlight_ = 0;
};

std::unique_ptr<App> app;

bool onAnimationFrame(double now, void*) {
    app->frame(now);
    return true;
}

}  // namespace
}  // namespace salitre

using namespace salitre;

extern "C" {

EMSCRIPTEN_KEEPALIVE void salitre_boot() {
    GpuContext::create(
        [](GpuContext gpu) {
            app = std::make_unique<App>(std::move(gpu), "#stage");
            emit("ready", "{\"adapter\":%s,\"timestamps\":%s}",
                 quoted(app->gpu().description).c_str(),
                 app->gpu().hasTimestamps ? "true" : "false");
        },
        [](std::string message) { emit("failed", "{\"message\":%s}", quoted(message).c_str()); },
        [](std::string message) { emit("gpuerror", "{\"message\":%s}", quoted(message).c_str()); });
}
EMSCRIPTEN_KEEPALIVE void salitre_run() {
    emscripten_request_animation_frame_loop(onAnimationFrame, nullptr);
}
EMSCRIPTEN_KEEPALIVE void salitre_load(std::uint32_t scene, std::uint32_t ny) {
    app->load(static_cast<SceneId>(std::min(scene, kSceneCount - 1)), std::clamp(ny, 48u, 720u));
}
EMSCRIPTEN_KEEPALIVE void salitre_resize(std::uint32_t w, std::uint32_t h) { app->resize(w, h); }
EMSCRIPTEN_KEEPALIVE void salitre_pointer(float x, float y, int down) {
    app->setPointer(x, y, down != 0);
}
EMSCRIPTEN_KEEPALIVE void salitre_view(std::uint32_t mode) {
    app->setMode(static_cast<ViewMode>(std::min(mode, 2u)));
}
EMSCRIPTEN_KEEPALIVE void salitre_pause(int paused) { app->setPaused(paused != 0); }
EMSCRIPTEN_KEEPALIVE void salitre_speed(float speed) {
    app->setSpeed(std::clamp(speed, 0.05f, 2.0f));
}
EMSCRIPTEN_KEEPALIVE void salitre_compare(std::uint32_t scene, std::uint32_t ny,
                                          std::uint32_t steps) {
    app->compare(static_cast<SceneId>(scene), ny, steps);
}
EMSCRIPTEN_KEEPALIVE void salitre_bench(std::uint32_t scene, std::uint32_t ny,
                                        std::uint32_t warmup, std::uint32_t steps) {
    app->bench(static_cast<SceneId>(scene), ny, warmup, steps);
}

}  // extern "C"
