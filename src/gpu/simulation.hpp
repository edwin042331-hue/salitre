// MLS-MPM on the GPU: four compute kernels per step over particle and grid storage buffers.
#pragma once

#include <functional>

#include "core/types.hpp"
#include "gpu/context.hpp"
#include "gpu/profiler.hpp"

namespace salitre {

// Pipelines do not depend on the scene, so they are compiled once and shared by every simulation.
struct SimulationPipelines {
    explicit SimulationPipelines(const GpuContext& gpu);
    wgpu::ComputePipeline clear, particlesToGrid, grid, gridToParticles;
};

class GpuSimulation {
  public:
    GpuSimulation(const GpuContext& gpu, const SimulationPipelines& pipelines,
                  const SimParams& params, const ParticleSet& particles);

    // Records `steps` time steps in a single compute pass.
    void encode(const wgpu::CommandEncoder& encoder, std::uint32_t steps) const;
    // Same work with one timed pass per kernel. Needs 4 * steps passes of profiler capacity.
    void encodeProfiled(const wgpu::CommandEncoder& encoder, std::uint32_t steps,
                        Profiler& profiler) const;

    void setParams(const SimParams& params);
    const SimParams& params() const { return params_; }

    void readback(std::function<void(std::vector<ParticleMotion>)> done) const;

    const wgpu::Buffer& motionBuffer() const { return motion_; }
    const wgpu::Buffer& strainBuffer() const { return strain_; }
    const wgpu::Buffer& tagBuffer() const { return tags_; }

  private:
    void dispatch(const wgpu::ComputePassEncoder& pass, Kernel kernel) const;

    const GpuContext& gpu_;
    const SimulationPipelines& pipelines_;
    SimParams params_;
    wgpu::Buffer uniforms_, motion_, strain_, tags_, grid_;
    wgpu::BindGroup clearGroup_, p2gGroup_, gridGroup_, g2pGroup_;
};

}  // namespace salitre
