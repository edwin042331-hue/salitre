#include "gpu/context.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace salitre {
namespace {

std::string text(wgpu::StringView view) { return std::string(std::string_view(view)); }

}  // namespace

void GpuContext::create(Ready ready, Failed failed, std::function<void(std::string)> onError) {
    auto context = std::make_shared<GpuContext>();
    context->instance = wgpu::CreateInstance(nullptr);
    if (!context->instance) return failed("WebGPU is not available in this browser");

    wgpu::RequestAdapterOptions options{};
    options.powerPreference = wgpu::PowerPreference::HighPerformance;
    context->instance.RequestAdapter(
        &options, wgpu::CallbackMode::AllowSpontaneous,
        [context, ready, failed, onError](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter,
                                          wgpu::StringView message) {
            if (status != wgpu::RequestAdapterStatus::Success) {
                return failed("No WebGPU adapter: " + text(message));
            }
            context->adapter = std::move(adapter);
            wgpu::AdapterInfo info{};
            context->adapter.GetInfo(&info);
            context->description = text(info.vendor) + " " + text(info.architecture);

            std::vector<wgpu::FeatureName> features;
            if (context->adapter.HasFeature(wgpu::FeatureName::TimestampQuery)) {
                features.push_back(wgpu::FeatureName::TimestampQuery);
                context->hasTimestamps = true;
            }
            wgpu::DeviceDescriptor descriptor{};
            descriptor.label = "salitre";
            descriptor.requiredFeatures = features.data();
            descriptor.requiredFeatureCount = features.size();
            // The callback outlives this scope, hence the deliberately leaked copy.
            descriptor.SetUncapturedErrorCallback(
                [](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message,
                   std::function<void(std::string)>* report) { (*report)(text(message)); },
                new std::function<void(std::string)>(onError));

            context->adapter.RequestDevice(
                &descriptor, wgpu::CallbackMode::AllowSpontaneous,
                [context, ready, failed](wgpu::RequestDeviceStatus deviceStatus,
                                         wgpu::Device device, wgpu::StringView deviceMessage) {
                    if (deviceStatus != wgpu::RequestDeviceStatus::Success) {
                        return failed("No WebGPU device: " + text(deviceMessage));
                    }
                    context->device = std::move(device);
                    context->queue = context->device.GetQueue();
                    ready(*context);
                });
        });
}

wgpu::Buffer GpuContext::createBuffer(std::string_view label, std::uint64_t size,
                                      wgpu::BufferUsage usage) const {
    wgpu::BufferDescriptor descriptor{};
    descriptor.label = label;
    descriptor.size = size;
    descriptor.usage = usage;
    return device.CreateBuffer(&descriptor);
}

wgpu::ShaderModule GpuContext::createShader(std::string_view label,
                                            std::string_view source) const {
    wgpu::ShaderSourceWGSL wgsl{};
    wgsl.code = source;
    wgpu::ShaderModuleDescriptor descriptor{};
    descriptor.nextInChain = &wgsl;
    descriptor.label = label;
    return device.CreateShaderModule(&descriptor);
}

wgpu::ComputePipeline GpuContext::createCompute(std::string_view label,
                                                std::string_view source) const {
    wgpu::ComputePipelineDescriptor descriptor{};
    descriptor.label = label;
    descriptor.compute.module = createShader(label, source);
    descriptor.compute.entryPoint = "main";
    return device.CreateComputePipeline(&descriptor);
}

wgpu::BindGroup GpuContext::bind(const wgpu::BindGroupLayout& layout,
                                 std::initializer_list<wgpu::Buffer> buffers) const {
    std::vector<wgpu::BindGroupEntry> entries;
    for (const wgpu::Buffer& buffer : buffers) {
        wgpu::BindGroupEntry entry{};
        entry.binding = static_cast<std::uint32_t>(entries.size());
        entry.buffer = buffer;
        entry.size = buffer.GetSize();
        entries.push_back(entry);
    }
    wgpu::BindGroupDescriptor descriptor{};
    descriptor.layout = layout;
    descriptor.entryCount = entries.size();
    descriptor.entries = entries.data();
    return device.CreateBindGroup(&descriptor);
}

}  // namespace salitre
