#include "gpu/simulation.hpp"

#include <span>
#include <string>
#include <utility>

#include "shaders.hpp"

namespace salitre {
namespace {

constexpr std::uint32_t kWorkgroup = 64;
constexpr std::uint32_t groupsFor(std::uint32_t items) {
    return (items + kWorkgroup - 1) / kWorkgroup;
}

}  // namespace

SimulationPipelines::SimulationPipelines(const GpuContext& gpu) {
    const auto make = [&](const char* label, const char* source) {
        return gpu.createCompute(label, std::string(shaders::common) + source);
    };
    link = make("link", shaders::link);
    cells = make("cells", shaders::cells);
    nodes = make("nodes", shaders::nodes);
    gridToParticles = make("g2p", shaders::g2p);
}

GpuSimulation::GpuSimulation(const GpuContext& gpu, const SimulationPipelines& pipelines,
                             const SimParams& params, const ParticleSet& particles)
    : gpu_(gpu), pipelines_(pipelines), params_(params) {
    using Usage = wgpu::BufferUsage;
    uniforms_ = gpu.createBuffer<SimParams>("params", std::span(&params_, 1), Usage::Uniform);
    motion_ = gpu.createBuffer<ParticleMotion>("motion", particles.motion,
                                               Usage::Storage | Usage::CopySrc);
    strain_ = gpu.createBuffer<ParticleStrain>("strain", particles.strain, Usage::Storage);
    tags_ = gpu.createBuffer<std::uint32_t>("tags", particles.tag, Usage::Storage);
    const std::uint64_t nodes = std::uint64_t{params.nx} * params.ny;
    heads_ = gpu.createBuffer("heads", 4 * nodes, Usage::Storage);
    next_ = gpu.createBuffer("next", 4ull * params.particleCount, Usage::Storage);
    cells_ = gpu.createBuffer("cells", 9 * 16 * nodes, Usage::Storage);
    grid_ = gpu.createBuffer("grid", 16 * nodes, Usage::Storage);

    cellsGroup_ = gpu.bind(pipelines.cells.GetBindGroupLayout(0),
                           {uniforms_, motion_, tags_, next_, heads_, cells_});
    nodesGroup_ = gpu.bind(pipelines.nodes.GetBindGroupLayout(0), {uniforms_, cells_, grid_});
    g2pGroup_ = gpu.bind(pipelines.gridToParticles.GetBindGroupLayout(0),
                         {uniforms_, grid_, tags_, motion_, strain_, heads_, next_});

    const wgpu::CommandEncoder encoder = gpu.device.CreateCommandEncoder();
    const wgpu::ComputePassEncoder pass = encoder.BeginComputePass();
    pass.SetPipeline(pipelines.link);
    pass.SetBindGroup(0, gpu.bind(pipelines.link.GetBindGroupLayout(0),
                                  {uniforms_, motion_, heads_, next_}));
    pass.DispatchWorkgroups(groupsFor(params.particleCount));
    pass.End();
    const wgpu::CommandBuffer commands = encoder.Finish();
    gpu.queue.Submit(1, &commands);
}

GpuSimulation::~GpuSimulation() {
    for (const wgpu::Buffer& buffer :
         {uniforms_, motion_, strain_, tags_, heads_, next_, cells_, grid_}) {
        buffer.Destroy();
    }
}

void GpuSimulation::dispatch(const wgpu::ComputePassEncoder& pass, Kernel kernel) const {
    const std::uint32_t nodes = groupsFor(params_.nx * params_.ny);
    const std::uint32_t particles = groupsFor(params_.particleCount);
    switch (kernel) {
        case Kernel::Cells:
            pass.SetPipeline(pipelines_.cells);
            pass.SetBindGroup(0, cellsGroup_);
            pass.DispatchWorkgroups(nodes);
            break;
        case Kernel::Nodes:
            pass.SetPipeline(pipelines_.nodes);
            pass.SetBindGroup(0, nodesGroup_);
            pass.DispatchWorkgroups(nodes);
            break;
        case Kernel::GridToParticles:
            pass.SetPipeline(pipelines_.gridToParticles);
            pass.SetBindGroup(0, g2pGroup_);
            pass.DispatchWorkgroups(particles);
            break;
    }
}

void GpuSimulation::encode(const wgpu::CommandEncoder& encoder, std::uint32_t steps) const {
    const wgpu::ComputePassEncoder pass = encoder.BeginComputePass();
    for (std::uint32_t n = 0; n < steps; ++n) {
        for (std::uint32_t k = 0; k < kKernelCount; ++k) dispatch(pass, static_cast<Kernel>(k));
    }
    pass.End();
}

void GpuSimulation::encodeProfiled(const wgpu::CommandEncoder& encoder, std::uint32_t steps,
                                   Profiler& profiler) const {
    for (std::uint32_t n = 0; n < steps; ++n) {
        for (std::uint32_t k = 0; k < kKernelCount; ++k) {
            const auto kernel = static_cast<Kernel>(k);
            const wgpu::ComputePassEncoder pass = profiler.beginPass(encoder, kernel);
            dispatch(pass, kernel);
            pass.End();
        }
    }
}

void GpuSimulation::setParams(const SimParams& params) {
    params_ = params;
    gpu_.queue.WriteBuffer(uniforms_, 0, &params_, sizeof(params_));
}

void GpuSimulation::readback(std::function<void(std::vector<ParticleMotion>)> done) const {
    const std::uint64_t bytes = motion_.GetSize();
    const wgpu::Buffer staging = gpu_.createBuffer(
        "motion.staging", bytes, wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst);
    const wgpu::CommandEncoder encoder = gpu_.device.CreateCommandEncoder();
    encoder.CopyBufferToBuffer(motion_, 0, staging, 0, bytes);
    const wgpu::CommandBuffer commands = encoder.Finish();
    gpu_.queue.Submit(1, &commands);
    staging.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::AllowSpontaneous,
                     [staging, bytes, done](wgpu::MapAsyncStatus status, wgpu::StringView) {
                         std::vector<ParticleMotion> result;
                         if (status == wgpu::MapAsyncStatus::Success) {
                             const auto* data = static_cast<const ParticleMotion*>(
                                 staging.GetConstMappedRange(0, bytes));
                             result.assign(data, data + bytes / sizeof(ParticleMotion));
                             staging.Unmap();
                         }
                         done(std::move(result));
                     });
}

}  // namespace salitre
