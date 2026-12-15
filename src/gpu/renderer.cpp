#include "gpu/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "shaders.hpp"

namespace salitre {
namespace {

constexpr wgpu::TextureFormat kFieldFormat = wgpu::TextureFormat::RGBA16Float;

wgpu::RenderPassColorAttachment colorTarget(const wgpu::TextureView& view) {
    wgpu::RenderPassColorAttachment target{};
    target.view = view;
    target.loadOp = wgpu::LoadOp::Clear;
    target.storeOp = wgpu::StoreOp::Store;
    target.clearValue = {0, 0, 0, 0};
    return target;
}

}  // namespace

Renderer::Renderer(const GpuContext& gpu, const char* canvasSelector) : gpu_(gpu) {
    wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector canvas{};
    canvas.selector = canvasSelector;
    wgpu::SurfaceDescriptor descriptor{};
    descriptor.nextInChain = &canvas;
    surface_ = gpu.instance.CreateSurface(&descriptor);
    wgpu::SurfaceCapabilities capabilities{};
    surface_.GetCapabilities(gpu.adapter, &capabilities);
    format_ = capabilities.formats[0];

    uniforms_ = gpu.createBuffer("view", sizeof(ViewUniforms),
                                 wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst);

    wgpu::BlendState additive{};
    additive.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::One};
    additive.alpha = additive.color;
    wgpu::BlendState over{};
    over.color = {wgpu::BlendOperation::Add, wgpu::BlendFactor::SrcAlpha,
                  wgpu::BlendFactor::OneMinusSrcAlpha};
    over.alpha = {wgpu::BlendOperation::Add, wgpu::BlendFactor::One,
                  wgpu::BlendFactor::OneMinusSrcAlpha};
    using Topology = wgpu::PrimitiveTopology;
    splat_ = createPipeline("splat", shaders::splat, kFieldFormat, &additive,
                            Topology::TriangleStrip);
    composite_ = createPipeline("composite", shaders::composite, format_, nullptr,
                                Topology::TriangleList);
    grains_ = createPipeline("grains", shaders::grains, format_, &over, Topology::TriangleStrip);

    wgpu::SamplerDescriptor linear{};
    linear.magFilter = wgpu::FilterMode::Linear;
    linear.minFilter = wgpu::FilterMode::Linear;
    sampler_ = gpu.device.CreateSampler(&linear);
}

wgpu::RenderPipeline Renderer::createPipeline(const char* label, const char* source,
                                              wgpu::TextureFormat format,
                                              const wgpu::BlendState* blend,
                                              wgpu::PrimitiveTopology topology) const {
    const wgpu::ShaderModule module = gpu_.createShader(label, source);
    wgpu::ColorTargetState target{};
    target.format = format;
    target.blend = blend;
    wgpu::FragmentState fragment{};
    fragment.module = module;
    fragment.entryPoint = "fragmentMain";
    fragment.targetCount = 1;
    fragment.targets = &target;
    wgpu::RenderPipelineDescriptor descriptor{};
    descriptor.label = label;
    descriptor.vertex.module = module;
    descriptor.vertex.entryPoint = "vertexMain";
    descriptor.fragment = &fragment;
    descriptor.primitive.topology = topology;
    return gpu_.device.CreateRenderPipeline(&descriptor);
}

void Renderer::resize(std::uint32_t width, std::uint32_t height) {
    if (width == width_ && height == height_) return;
    width_ = width;
    height_ = height;
    wgpu::SurfaceConfiguration configuration{};
    configuration.device = gpu_.device;
    configuration.format = format_;
    configuration.width = width;
    configuration.height = height;
    surface_.Configure(&configuration);

    wgpu::TextureDescriptor descriptor{};
    descriptor.label = "water field";
    // Half resolution: the field is smooth and splat overdraw is what costs.
    descriptor.size = {(width + 1) / 2, (height + 1) / 2, 1};
    descriptor.format = kFieldFormat;
    descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
    field_ = gpu_.device.CreateTexture(&descriptor).CreateView();

    std::array<wgpu::BindGroupEntry, 3> entries{};
    entries[0].binding = 0;
    entries[0].buffer = uniforms_;
    entries[1].binding = 1;
    entries[1].textureView = field_;
    entries[2].binding = 2;
    entries[2].sampler = sampler_;
    wgpu::BindGroupDescriptor group{};
    group.layout = composite_.GetBindGroupLayout(0);
    group.entryCount = entries.size();
    group.entries = entries.data();
    compositeGroup_ = gpu_.device.CreateBindGroup(&group);
}

void Renderer::attach(const GpuSimulation& simulation) {
    simulation_ = &simulation;
    splatGroup_ = gpu_.bind(splat_.GetBindGroupLayout(0),
                            {uniforms_, simulation.motionBuffer(), simulation.tagBuffer()});
    grainsGroup_ = gpu_.bind(grains_.GetBindGroupLayout(0),
                             {uniforms_, simulation.motionBuffer(), simulation.tagBuffer(),
                              simulation.strainBuffer()});
}

void Renderer::encode(const wgpu::CommandEncoder& encoder) {
    if (!simulation_ || width_ == 0) return;
    const SimParams& p = simulation_->params();
    const auto wall = static_cast<float>(kWall);
    const ViewUniforms view{
        wall, wall, static_cast<float>(p.nx - 1 - 2 * kWall),
        static_cast<float>(p.ny - 1 - 2 * kWall), static_cast<float>(width_),
        static_cast<float>(height_), 0.5f / std::sqrt(p.particlesPerCell),
        static_cast<std::uint32_t>(mode_),
        // Full scale is the speed of a free fall from three quarters of the tank height.
        1.0f / std::sqrt(1.5f * p.gravity * static_cast<float>(p.ny)), p.waterStiffness, 0, 0};
    gpu_.queue.WriteBuffer(uniforms_, 0, &view, sizeof(view));

    wgpu::SurfaceTexture target{};
    surface_.GetCurrentTexture(&target);
    if (!target.texture) return;

    const wgpu::RenderPassColorAttachment field = colorTarget(field_);
    wgpu::RenderPassDescriptor fieldPass{};
    fieldPass.colorAttachmentCount = 1;
    fieldPass.colorAttachments = &field;
    wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&fieldPass);
    if (mode_ == ViewMode::Final) {
        pass.SetPipeline(splat_);
        pass.SetBindGroup(0, splatGroup_);
        pass.Draw(4, p.particleCount);
    }
    pass.End();

    const wgpu::RenderPassColorAttachment screen = colorTarget(target.texture.CreateView());
    wgpu::RenderPassDescriptor screenPass{};
    screenPass.colorAttachmentCount = 1;
    screenPass.colorAttachments = &screen;
    pass = encoder.BeginRenderPass(&screenPass);
    pass.SetPipeline(composite_);
    pass.SetBindGroup(0, compositeGroup_);
    pass.Draw(3);
    pass.SetPipeline(grains_);
    pass.SetBindGroup(0, grainsGroup_);
    pass.Draw(4, p.particleCount);
    pass.End();
}

}  // namespace salitre
