#include "gpu/profiler.hpp"

#include <cassert>
#include <utility>

namespace salitre {

Profiler::Profiler(const GpuContext& gpu, std::uint32_t maxPasses)
    : gpu_(gpu), capacity_(maxPasses) {
    wgpu::QuerySetDescriptor descriptor{};
    descriptor.type = wgpu::QueryType::Timestamp;
    descriptor.count = 2 * maxPasses;
    queries_ = gpu_.device.CreateQuerySet(&descriptor);
    const std::uint64_t bytes = 2ull * maxPasses * sizeof(std::uint64_t);
    resolved_ = gpu_.createBuffer("timestamps", bytes,
                                  wgpu::BufferUsage::QueryResolve | wgpu::BufferUsage::CopySrc);
    staging_ = gpu_.createBuffer("timestamps.staging", bytes,
                                 wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst);
}

wgpu::ComputePassEncoder Profiler::beginPass(const wgpu::CommandEncoder& encoder, Kernel kernel) {
    assert(passes_.size() < capacity_);
    const auto index = static_cast<std::uint32_t>(passes_.size());
    passes_.push_back(kernel);
    wgpu::PassTimestampWrites writes{};
    writes.querySet = queries_;
    writes.beginningOfPassWriteIndex = 2 * index;
    writes.endOfPassWriteIndex = 2 * index + 1;
    wgpu::ComputePassDescriptor descriptor{};
    descriptor.timestampWrites = &writes;
    return encoder.BeginComputePass(&descriptor);
}

void Profiler::resolve(const wgpu::CommandEncoder& encoder) {
    const auto count = static_cast<std::uint32_t>(2 * passes_.size());
    encoder.ResolveQuerySet(queries_, 0, count, resolved_, 0);
    encoder.CopyBufferToBuffer(resolved_, 0, staging_, 0, count * sizeof(std::uint64_t));
}

void Profiler::read(std::function<void(Nanoseconds)> done) {
    const std::size_t bytes = 2 * passes_.size() * sizeof(std::uint64_t);
    staging_.MapAsync(
        wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::AllowSpontaneous,
        [staging = staging_, passes = passes_, bytes, done](wgpu::MapAsyncStatus status,
                                                            wgpu::StringView) {
            Nanoseconds total{};
            if (status == wgpu::MapAsyncStatus::Success) {
                const auto* t =
                    static_cast<const std::uint64_t*>(staging.GetConstMappedRange(0, bytes));
                for (std::size_t n = 0; n < passes.size(); ++n) {
                    // Drivers may report an end before its beginning when a counter resets.
                    if (t[2 * n + 1] > t[2 * n]) {
                        total[static_cast<std::size_t>(passes[n])] +=
                            static_cast<double>(t[2 * n + 1] - t[2 * n]);
                    }
                }
                staging.Unmap();
            }
            done(total);
        });
}

}  // namespace salitre
