// MLS-MPM on the GPU: three compute kernels per step over particle and grid storage buffers.
#pragma once

#include <functional>
#include <vector>

#include "core/types.hpp"
#include "gpu/context.hpp"
#include "gpu/profiler.hpp"

namespace salitre {

// Pipelines do not depend on the scene, so they are compiled once and shared by every simulation.
struct SimulationPipelines {
    explicit SimulationPipelines(const GpuContext& gpu);
    wgpu::ComputePipeline link, cells, nodes, gridToParticles;
};

class GpuSimulation {
  public:
    GpuSimulation(const GpuContext& gpu, const SimulationPipelines& pipelines,
                  const SimParams& params, const ParticleSet& particles);
    // Frees GPU memory now instead of waiting for the browser's garbage collector.
    ~GpuSimulation();
    GpuSimulation(const GpuSimulation&) = delete;
    GpuSimulation& operator=(const GpuSimulation&) = delete;

    // Records `steps` time steps in a single compute pass.
    void encode(const wgpu::CommandEncoder& encoder, std::uint32_t steps) const;
    // Same work with one timed pass per kernel. Needs kKernelCount * steps passes of profiler capacity.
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
    wgpu::Buffer uniforms_, motion_, strain_, tags_, heads_, next_, cells_, grid_;
    wgpu::BindGroup cellsGroup_, nodesGroup_, g2pGroup_;
};

}  // namespace salitre
