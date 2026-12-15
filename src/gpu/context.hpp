// WebGPU device ownership and the few helpers every other GPU file needs.
#pragma once

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

namespace salitre {

struct GpuContext {
    wgpu::Instance instance;
    wgpu::Adapter adapter;
    wgpu::Device device;
    wgpu::Queue queue;
    bool hasTimestamps = false;
    std::string description;

    using Ready = std::function<void(GpuContext)>;
    using Failed = std::function<void(std::string)>;
    // Asynchronous: the browser resolves the adapter and device after main() has returned.
    static void create(Ready ready, Failed failed, std::function<void(std::string)> onError);

    wgpu::Buffer createBuffer(std::string_view label, std::uint64_t size,
                              wgpu::BufferUsage usage) const;
    template <typename T>
    wgpu::Buffer createBuffer(std::string_view label, std::span<const T> data,
                              wgpu::BufferUsage usage) const {
        wgpu::Buffer buffer =
            createBuffer(label, data.size_bytes(), usage | wgpu::BufferUsage::CopyDst);
        queue.WriteBuffer(buffer, 0, data.data(), data.size_bytes());
        return buffer;
    }

    wgpu::ShaderModule createShader(std::string_view label, std::string_view source) const;
    wgpu::ComputePipeline createCompute(std::string_view label, std::string_view source) const;
    wgpu::BindGroup bind(const wgpu::BindGroupLayout& layout,
                         std::initializer_list<wgpu::Buffer> buffers) const;
};

}  // namespace salitre
