#include <algorithm>
#include <bit>
#include <cmath>
#include <keke_import/obj.hpp>
#include <keke_klvk/projection.hpp>
#include <keke_klvk/renderer.hpp>
#include <klvk/application.hpp>
#include <klvk/filesystem/filesystem.hpp>
#include <klvk/mesh/procedural_mesh_generator.hpp>
#include <klvk/vulkan/descriptor_sets.hpp>
#include <klvk/vulkan/device_context.hpp>
#include <klvk/vulkan/gpu_buffer.hpp>
#include <klvk/vulkan/graphics_pipeline_builder.hpp>
#include <klvk/vulkan/texture.hpp>
#include <klvk/window.hpp>
#include <limits>
#include <map>
#include <stdexcept>

namespace keke
{
namespace
{
using Path = std::filesystem::path;
using MatrixRows = std::array<edt::Vec4f, 4>;

struct Instance
{
    V3 center;
    V3 size;
    V2 rotation;
    Color color;
};

struct Material
{
    std::unique_ptr<klvk::Texture> texture;
    klvk::DescriptorSets sampler;
};

Material BindTexture(klvk::DeviceContext& device, std::unique_ptr<klvk::Texture> texture)
{
    auto sampler = klvk::DescriptorSets::Builder(device)
                       .Binding(0, vk::DescriptorType::eCombinedImageSampler, vk::ShaderStageFlagBits::eFragment)
                       .Build();
    sampler.WriteImage(0, 0, texture->GetView(), texture->GetSampler());
    return {std::move(texture), std::move(sampler)};
}

struct Geometry
{
    klvk::GpuBuffer vertices;
    klvk::GpuBuffer indices;
    u32 count;
    V3 bounds{};
};

struct Frustum
{
    std::array<edt::Vec4f, 6> planes;
    explicit Frustum(const MatrixRows& row)
        : planes{row[3] + row[0], row[3] - row[0], row[3] + row[1], row[3] - row[1], row[2], row[3] - row[2]}
    {
        for (auto& plane : planes) plane /= V3{plane.x(), plane.y(), plane.z()}.Length();
    }

    [[nodiscard]] bool Visible(const Geometry& mesh, const Box& box) const
    {
        const float radius = (mesh.bounds * box.size).Length();
        const edt::Vec4f center{box.center, 1.f};
        for (const auto& plane : planes)
            if (plane.Dot(center) < -radius) return false;
        return true;
    }
};

Geometry Upload(klvk::DeviceContext& device, std::span<const ObjVertex> vertices, std::span<const u32> indices)
{
    Geometry geometry{
        klvk::GpuBuffer(device, vk::BufferUsageFlagBits::eVertexBuffer, vertices.size_bytes(), true),
        klvk::GpuBuffer(device, vk::BufferUsageFlagBits::eIndexBuffer, indices.size_bytes(), true),
        static_cast<u32>(indices.size())};
    for (const auto& vertex : vertices)
        for (size_t axis = 0; axis != 3; ++axis)
            geometry.bounds[axis] = std::max(geometry.bounds[axis], std::abs(vertex.position[axis]));
    geometry.vertices.Write(std::as_bytes(vertices));
    geometry.indices.Write(std::as_bytes(indices));
    return geometry;
}

Geometry MakeCube(klvk::DeviceContext& device)
{
    const auto cube = klvk::ProceduralMeshGenerator::GenerateCubeMesh();
    std::vector<ObjVertex> vertices;
    vertices.reserve(cube.vertices.size());
    for (std::size_t i = 0; i != cube.vertices.size(); ++i)
    {
        vertices.push_back({cube.vertices[i] * 0.5f, cube.normals[i], cube.texture_coordinates[i]});
    }
    return Upload(device, vertices, cube.indices);
}

Geometry MakeSprite(klvk::DeviceContext& device)
{
    const auto quad = klvk::ProceduralMeshGenerator::GenerateQuadMesh();
    std::vector<ObjVertex> vertices;
    vertices.reserve(quad.vertices.size());
    for (std::size_t i = 0; i != quad.vertices.size(); ++i)
    {
        vertices.push_back({V3{quad.vertices[i] * 0.5f, 0.f}, {}, quad.texture_coordinates[i]});
    }
    return Upload(device, vertices, quad.indices);
}

vk::UniquePipeline MakePipeline(klvk::Application& app, const klvk::PipelineLayout& layout, vk::CompareOp depth)
{
    const auto shaders = app.GetShaderDir() / "keke";
    return klvk::GraphicsPipelineBuilder(app)
        .Layout(layout)
        .VertexShaderFile(shaders / "scene.vert.slang")
        .FragmentShaderFile(shaders / "scene.frag.slang")
        .VertexBinding(0, sizeof(ObjVertex), vk::VertexInputRate::eVertex)
        .VertexBinding(1, sizeof(Instance), vk::VertexInputRate::eInstance)
        .VertexAttribute(0, 0, vk::Format::eR32G32B32Sfloat, offsetof(ObjVertex, position))
        .VertexAttribute(1, 0, vk::Format::eR32G32B32Sfloat, offsetof(ObjVertex, normal))
        .VertexAttribute(2, 0, vk::Format::eR32G32Sfloat, offsetof(ObjVertex, uv))
        .VertexAttribute(3, 1, vk::Format::eR32G32B32Sfloat, offsetof(Instance, center))
        .VertexAttribute(4, 1, vk::Format::eR32G32B32Sfloat, offsetof(Instance, size))
        .VertexAttribute(5, 1, vk::Format::eR32G32Sfloat, offsetof(Instance, rotation))
        .VertexAttribute(6, 1, vk::Format::eR32G32B32A32Sfloat, offsetof(Instance, color))
        .DepthTest(depth)
        .AlphaBlend()
        .Build();
}

struct Batch
{
    const Geometry* geometry;
    vk::DescriptorSet sampler;
    u32 first;
    u32 count;
};

struct ViewUploads
{
    std::vector<klvk::GpuBuffer> buffers;

    vk::Buffer Write(klvk::DeviceContext& device, std::size_t view, std::span<const Instance> instances)
    {
        if (view == buffers.size()) buffers.emplace_back();
        auto& buffer = buffers.at(view);
        if (buffer.GetSize() < instances.size_bytes())
        {
            const auto size = std::bit_ceil(instances.size_bytes());
            buffer = klvk::GpuBuffer(device, vk::BufferUsageFlagBits::eVertexBuffer, size, true);
        }
        buffer.Write(std::as_bytes(instances));
        return buffer.GetHandle();
    }
};
}  // namespace

struct Renderer::Impl
{
    klvk::Application& app;
    klvk::DeviceContext& device;
    Geometry cube;
    Geometry quad;
    Material white;
    struct Resources
    {
        Path directory;
        std::map<Path, Geometry> meshes;
        std::map<Path, Material> materials;
    };
    Resources game;
    using SceneCache = std::map<Path, Resources>;
    std::shared_ptr<SceneCache> scenes;
    std::array<std::vector<std::shared_ptr<SceneCache>>, klvk::Application::kFramesInFlight> leases;
    klvk::PipelineLayout layout;
    vk::UniquePipeline solid;
    vk::UniquePipeline overlay;
    std::array<ViewUploads, klvk::Application::kFramesInFlight> uploads;
    std::size_t last_slot = klvk::Application::kFramesInFlight;
    float last_time = -1.f;
    std::size_t next_view = 0;
    std::vector<Instance> instances;
    std::vector<Batch> batches;

    Impl(klvk::Application& host, Path root)
        : app(host),
          device(host.GetDeviceContext()),
          cube(MakeCube(device)),
          quad(MakeSprite(device)),
          white(BindTexture(device, klvk::Texture::CreateRgba8(device, {1, 1}, std::array<u8, 4>{255, 255, 255, 255})))
    {
        game.directory = root.empty() ? host.GetContentDir() : std::move(root);
        app.SetDepthBufferEnabled(true);
        const std::array ranges{vk::PushConstantRange{vk::ShaderStageFlagBits::eVertex, 0, sizeof(MatrixRows)}};
        const std::array sets{white.sampler.GetLayoutView()};
        layout = klvk::PipelineLayout(device, sets, ranges);
        solid = MakePipeline(app, layout, vk::CompareOp::eLess);
        overlay = MakePipeline(app, layout, vk::CompareOp::eAlways);
    }

    ~Impl() { device.WaitIdleNoexcept(); }

    static Path Resolve(const Resources& resources, const Path& relative)
    {
        const auto root = std::filesystem::canonical(resources.directory);
        const auto path = std::filesystem::canonical(root / relative);
        const auto suffix = path.lexically_relative(root);
        if (relative.is_absolute() || suffix.empty() || *suffix.begin() == "..")
            throw std::runtime_error("Asset outside game content directory: " + relative.string());
        return path;
    }

    const Geometry& Mesh(Resources& resources, const Path& path)
    {
        if (path.empty()) return cube;
        auto& meshes = resources.meshes;
        if (const auto existing = meshes.find(path); existing != meshes.end()) return existing->second;
        const ObjMesh source = LoadObj(Resolve(resources, path));
        return meshes.emplace(path, Upload(device, source.vertices, source.indices)).first->second;
    }

    vk::DescriptorSet Texture(Resources& resources, const Path& path)
    {
        if (path.empty()) return white.sampler.Get(0);
        auto& materials = resources.materials;
        if (const auto existing = materials.find(path); existing != materials.end())
            return existing->second.sampler.Get(0);
        std::vector<u8> bytes;
        klvk::Filesystem::ReadFile(Resolve(resources, path), bytes);
        auto texture = klvk::Texture::CreateFromEncoded(device, bytes);
        if (!texture) throw std::runtime_error("Cannot decode texture: " + path.string());
        return materials.emplace(path, BindTexture(device, std::move(texture))).first->second.sampler.Get(0);
    }

    void Add(const Geometry& mesh, vk::DescriptorSet sampler, V3 center, V3 size, float yaw, Color color)
    {
        if (batches.empty() || batches.back().geometry != &mesh || batches.back().sampler != sampler)
        {
            batches.push_back({&mesh, sampler, static_cast<u32>(instances.size()), 0});
        }
        instances.push_back({center, size, {std::cos(yaw), std::sin(yaw)}, color});
        ++batches.back().count;
    }

    void DrawBatches(
        std::span<const Batch> draws,
        vk::Pipeline pipeline,
        const MatrixRows& projection,
        vk::Buffer buffer) const
    {
        if (draws.empty()) return;
        const auto cmd = app.GetCurrentCommandBuffer();
        cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
        cmd.pushConstants(layout.GetHandle(), vk::ShaderStageFlagBits::eVertex, 0, sizeof(projection), &projection);
        for (const Batch& draw : draws)
        {
            const std::array descriptors{draw.sampler};
            cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layout.GetHandle(), 0, descriptors, {});
            const std::array bindings{draw.geometry->vertices.GetHandle(), buffer};
            constexpr std::array<vk::DeviceSize, 2> offsets{};
            cmd.bindVertexBuffers(0, bindings, offsets);
            cmd.bindIndexBuffer(draw.geometry->indices.GetHandle(), 0, vk::IndexType::eUint32);
            cmd.drawIndexed(draw.geometry->count, draw.count, 0, 0, draw.first);
        }
    }

    void Draw(const Frame& frame, V2 origin, V2 extent)
    {
        const auto slot = app.GetFrameInFlightIndex();
        const float time = app.GetCurrentFrameStartTime();
        if (last_slot != slot || time > last_time)
        {
            leases[slot].clear();
            next_view = 0;
            last_slot = slot;
            last_time = time;
        }

        const V2 screen = app.GetWindow().GetSize2f();
        const V2 end = origin + extent;
        if (!(origin.x() >= -0.5f && origin.y() >= -0.5f && extent.x() > 0 && extent.y() > 0 &&
              end.x() <= screen.x() + 0.5f && end.y() <= screen.y() + 0.5f))
            return;
        origin.x() = std::max(0.f, origin.x());
        origin.y() = std::max(0.f, origin.y());
        extent.x() = std::min(extent.x(), screen.x() - origin.x());
        extent.y() = std::min(extent.y(), screen.y() - origin.y());
        if (extent.x() <= 0.f || extent.y() <= 0.f || (frame.boxes.empty() && frame.sprites.empty())) return;
        if (frame.boxes.size() + frame.sprites.size() > std::numeric_limits<u32>::max())
            throw std::length_error("Too many instances");
        instances.clear();
        batches.clear();
        const auto resourcesFor = [&](AssetRoot root) -> Resources&
        {
            if (root == AssetRoot::Content) return game;
            if (!scenes) scenes = std::make_shared<SceneCache>();
            auto& pinned = leases[slot];
            if (pinned.empty() || pinned.back() != scenes) pinned.push_back(scenes);
            const Path& directory = frame.scene_root.empty() ? game.directory : frame.scene_root;
            auto [it, created] = scenes->try_emplace(directory);
            if (created) it->second.directory = directory;
            return it->second;
        };
        const Projection projection(frame, origin, extent);
        const Frustum frustum(projection.ClipRows());
        for (const Box& box : frame.boxes)
        {
            auto& resources = resourcesFor(box.asset_root);
            const Geometry& mesh = Mesh(resources, box.mesh);
            if (frustum.Visible(mesh, box))
                Add(mesh, Texture(resources, box.texture), box.center, box.size, box.yaw, box.color);
        }
        const auto solids = batches.size();
        for (const Sprite& sprite : frame.sprites)
        {
            auto& resources = resourcesFor(sprite.asset_root);
            Add(quad,
                Texture(resources, sprite.texture),
                V3{sprite.center, 0.f},
                V3{sprite.size, 1.f},
                sprite.angle,
                sprite.color);
        }
        if (instances.empty()) return;
        const auto buffer = uploads[slot].Write(device, next_view, instances);
        ++next_view;
        const auto cmd = app.GetCurrentCommandBuffer();
        const auto viewport = [cmd](V2 start, V2 size)
        {
            const std::array views{vk::Viewport{start.x(), start.y() + size.y(), size.x(), -size.y(), 0.f, 1.f}};
            const std::array scissors{vk::Rect2D{
                {static_cast<i32>(start.x()), static_cast<i32>(start.y())},
                {static_cast<u32>(std::ceil(size.x())), static_cast<u32>(std::ceil(size.y()))}}};
            cmd.setViewport(0, views);
            cmd.setScissor(0, scissors);
        };
        viewport(origin, extent);
        const MatrixRows canvas{
            edt::Vec4f{2.f / 1280.f, 0, 0, -1},
            edt::Vec4f{0, -2.f / 720.f, 0, 1},
            edt::Vec4f{0, 0, 0, 0},
            edt::Vec4f{0, 0, 0, 1}};
        const std::span<const Batch> draws{batches};
        DrawBatches(draws.first(solids), solid.get(), projection.ClipRows(), buffer);
        DrawBatches(draws.subspan(solids), overlay.get(), canvas, buffer);
        viewport({}, screen);
    }
};

Renderer::Renderer(klvk::Application& app, Path content) : impl_(std::make_unique<Impl>(app, std::move(content))) {}
Renderer::~Renderer() = default;
void Renderer::InvalidateScene() noexcept
{
    impl_->scenes.reset();
}
void Renderer::Draw(const Frame& frame, V2 origin, V2 extent)
{
    impl_->Draw(frame, origin, extent);
}
}  // namespace keke
