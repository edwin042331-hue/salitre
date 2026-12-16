// Draws a simulation straight from its storage buffers; particle data never returns to the CPU.
#pragma once

#include "gpu/simulation.hpp"

namespace salitre {

enum class ViewMode : std::uint32_t { Final = 0, Speed = 1, Compression = 2 };

class Renderer {
  public:
    Renderer(const GpuContext& gpu, const char* canvasSelector);

    void resize(std::uint32_t width, std::uint32_t height);
    void attach(const GpuSimulation& simulation);
    void setMode(ViewMode mode) { mode_ = mode; }
    void encode(const wgpu::CommandEncoder& encoder);

  private:
    struct ViewUniforms {
        float originX, originY, extentX, extentY;
        float width, height, radius;
        std::uint32_t mode;
        float speedScale, waterStiffness, time, pad;
    };

    wgpu::RenderPipeline createPipeline(const char* label, const char* source,
                                        wgpu::TextureFormat format, const wgpu::BlendState* blend,
                                        wgpu::PrimitiveTopology topology) const;

    const GpuContext& gpu_;
    wgpu::Surface surface_;
    wgpu::TextureFormat format_;
    std::uint32_t width_ = 0, height_ = 0;
    ViewMode mode_ = ViewMode::Final;

    const GpuSimulation* simulation_ = nullptr;
    wgpu::Buffer uniforms_;
    wgpu::RenderPipeline splat_, composite_, grains_;
    wgpu::BindGroup splatGroup_, compositeGroup_, grainsGroup_;
    wgpu::Sampler sampler_;
    wgpu::TextureView field_;
};

}  // namespace salitre
