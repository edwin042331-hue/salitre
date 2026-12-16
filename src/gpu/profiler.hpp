// GPU timestamps, one begin/end pair per compute pass, accumulated by kernel.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "gpu/context.hpp"

namespace salitre {

// In the order in which a time step runs them.
enum class Kernel : std::uint32_t { Cells, Nodes, GridToParticles };
inline constexpr std::size_t kKernelCount = 3;

class Profiler {
  public:
    using Nanoseconds = std::array<double, kKernelCount>;

    Profiler(const GpuContext& gpu, std::uint32_t maxPasses);

    wgpu::ComputePassEncoder beginPass(const wgpu::CommandEncoder& encoder, Kernel kernel);
    void resolve(const wgpu::CommandEncoder& encoder);
    // Total time per kernel over every pass recorded since construction.
    void read(std::function<void(Nanoseconds)> done);

  private:
    const GpuContext& gpu_;
    std::uint32_t capacity_;
    std::vector<Kernel> passes_;
    wgpu::QuerySet queries_;
    wgpu::Buffer resolved_, staging_;
};

}  // namespace salitre
