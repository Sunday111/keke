#include <algorithm>
#include <bit>
#include <cmath>
#include <keke_import/obj.hpp>
#include <keke_klvk/projection.hpp>
#include <keke_klvk/renderer.hpp>
#include <klvk/application.hpp>
#include <klvk/filesystem/filesystem.hpp>
#include <klvk/mesh/procedural_mesh_generator.hpp>
#include <klvk/rhi/graphics.hpp>
#include <klvk/window.hpp>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

namespace keke
{
namespace
{
namespace rhi = klvk::rhi;
using Path = std::filesystem::path;
using MatrixRows = std::array<edt::Vec4f, 4>;
static_assert(sizeof(MatrixRows) == 64);

struct Instance
{
    V3 center;
    V3 x, y, z;
    Color color;
};

struct Geometry
{
    rhi::Buffer vertices;
    rhi::Buffer indices;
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

    [[nodiscard]] bool Visible(const Geometry& mesh, const Box& box, const Basis& axes) const
    {
        const auto x = edt::Vec4f{axes.x * mesh.bounds.x(), 0};
        const auto y = edt::Vec4f{axes.y * mesh.bounds.y(), 0};
        const auto z = edt::Vec4f{axes.z * mesh.bounds.z(), 0};
        const edt::Vec4f center{box.center, 1.f};
        for (const auto& plane : planes)
            if (plane.Dot(center) + std::abs(plane.Dot(x)) + std::abs(plane.Dot(y)) + std::abs(plane.Dot(z)) < 0)
                return false;
        return true;
    }
};

Geometry Upload(rhi::Graphics& device, std::span<const ObjVertex> vertices, std::span<const u32> indices)
{
    Geometry geometry{
        device.CreateBuffer(rhi::BufferUsage::Vertex, vertices.size_bytes()),
        device.CreateBuffer(rhi::BufferUsage::Index, indices.size_bytes()),
        static_cast<u32>(indices.size())};
    for (const auto& vertex : vertices)
        for (size_t axis = 0; axis != 3; ++axis)
            geometry.bounds[axis] = std::max(geometry.bounds[axis], std::abs(vertex.position[axis]));
    geometry.vertices.Write(std::as_bytes(vertices));
    geometry.indices.Write(std::as_bytes(indices));
    return geometry;
}

Geometry MakeCube(rhi::Graphics& device)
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

Geometry MakeSprite(rhi::Graphics& device)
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

rhi::Pipeline MakePipeline(rhi::Graphics& device, const Path& shaders, rhi::Depth depth)
{
    return device.CreatePipeline({
        .vertex = shaders / "scene.vert.slang",
        .fragment = shaders / "scene.frag.slang",
        .bindings = {{0, sizeof(ObjVertex), false}, {1, sizeof(Instance), true}},
        .attributes =
            {{0, 0, rhi::VertexFormat::Float3, offsetof(ObjVertex, position)},
             {1, 0, rhi::VertexFormat::Float3, offsetof(ObjVertex, normal)},
             {2, 0, rhi::VertexFormat::Float2, offsetof(ObjVertex, uv)},
             {3, 1, rhi::VertexFormat::Float3, offsetof(Instance, center)},
             {4, 1, rhi::VertexFormat::Float3, offsetof(Instance, x)},
             {5, 1, rhi::VertexFormat::Float3, offsetof(Instance, y)},
             {6, 1, rhi::VertexFormat::Float3, offsetof(Instance, z)},
             {7, 1, rhi::VertexFormat::Float4, offsetof(Instance, color)}},
        .textures = 1,
        .constant_bytes = sizeof(MatrixRows),
        .depth = depth,
        .blend = klvk::rhi::Blend::Straight,
    });
}

struct Batch
{
    const Geometry* geometry;
    const rhi::Texture* texture;
    u32 first;
    u32 count;
};

struct ViewUploads
{
    std::vector<rhi::Buffer> buffers;

    const rhi::Buffer& Write(rhi::Graphics& device, std::size_t view, std::span<const Instance> instances)
    {
        if (view == buffers.size()) buffers.emplace_back();
        auto& buffer = buffers.at(view);
        if (buffer.Size() < instances.size_bytes())
        {
            const auto size = std::bit_ceil(instances.size_bytes());
            buffer = device.CreateBuffer(rhi::BufferUsage::Vertex, size);
        }
        buffer.Write(std::as_bytes(instances));
        return buffer;
    }
};
}  // namespace

struct Renderer::Impl
{
    klvk::Application& app;
    rhi::Graphics device;
    Geometry cube;
    Geometry quad;
    rhi::Texture white;
    struct Resources
    {
        Path directory;
        std::map<Path, Geometry> meshes;
        std::map<Path, rhi::Texture> textures;
    };
    Resources game;
    std::map<Path, Resources> scenes;
    rhi::Pipeline solid;
    rhi::Pipeline overlay;
    std::array<ViewUploads, klvk::Application::kFramesInFlight> uploads;
    std::optional<u64> last_frame;
    std::size_t next_view = 0;
    std::vector<Instance> instances;
    std::vector<Batch> batches;

    Impl(klvk::Application& host, Path root)
        : app(host),
          device(host),
          cube(MakeCube(device)),
          quad(MakeSprite(device)),
          white(device.CreateRgba8({1, 1}, std::array<u8, 4>{255, 255, 255, 255}))
    {
        game.directory = root.empty() ? host.GetContentDir() : std::move(root);
        app.SetDepthBufferEnabled(true);
        const Path shaders = app.GetShaderDir() / "keke";
        solid = MakePipeline(device, shaders, rhi::Depth::Less);
        overlay = MakePipeline(device, shaders, rhi::Depth::Always);
    }

    ~Impl() { device.WaitIdle(); }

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

    const rhi::Texture& Texture(Resources& resources, const Path& path)
    {
        if (path.empty()) return white;
        auto& textures = resources.textures;
        if (const auto existing = textures.find(path); existing != textures.end()) return existing->second;
        std::vector<u8> bytes;
        klvk::Filesystem::ReadFile(Resolve(resources, path), bytes);
        try
        {
            return textures.emplace(path, device.CreateFromEncoded(bytes)).first->second;
        }
        catch (const std::invalid_argument& error)
        {
            throw std::runtime_error("Cannot load texture " + path.string() + ": " + error.what());
        }
    }

    void Add(const Geometry& mesh, const rhi::Texture& texture, V3 center, const Basis& axes, Color color)
    {
        if (batches.empty() || batches.back().geometry != &mesh || batches.back().texture != &texture)
        {
            batches.push_back({&mesh, &texture, static_cast<u32>(instances.size()), 0});
        }
        instances.push_back({center, axes.x, axes.y, axes.z, color});
        ++batches.back().count;
    }

    void DrawBatches(
        std::span<const Batch> draws,
        const rhi::Pipeline& pipeline,
        const MatrixRows& projection,
        const rhi::Buffer& buffer)
    {
        if (draws.empty()) return;
        device.SetPipeline(pipeline);
        device.SetConstants(std::as_bytes(std::span{projection}));
        device.SetVertexBuffer(1, buffer);
        for (const Batch& draw : draws)
        {
            device.SetTexture(0, *draw.texture);
            device.SetVertexBuffer(0, draw.geometry->vertices);
            device.SetIndexBuffer(draw.geometry->indices);
            device.DrawIndexed(draw.geometry->count, draw.count, draw.first);
        }
    }

    void Draw(const Frame& frame, V2 origin, V2 extent)
    {
        const auto slot = app.GetFrameInFlightIndex();
        const auto id = app.GetFrameId();
        if (last_frame != id)
        {
            next_view = 0;
            last_frame = id;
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
            const Path& directory = frame.scene_root.empty() ? game.directory : frame.scene_root;
            auto [it, created] = scenes.try_emplace(directory);
            if (created) it->second.directory = directory;
            return it->second;
        };
        const Projection projection(frame, origin, extent);
        const Frustum frustum(projection.ClipRows());
        for (const Box& box : frame.boxes)
        {
            auto& resources = resourcesFor(box.asset_root);
            const Geometry& mesh = Mesh(resources, box.mesh);
            const auto axes = box.Model();
            if (frustum.Visible(mesh, box, axes))
                Add(mesh, Texture(resources, box.texture), box.center, axes, box.color);
        }
        const auto solids = batches.size();
        for (const Sprite& sprite : frame.sprites)
        {
            auto& resources = resourcesFor(sprite.asset_root);
            Add(quad, Texture(resources, sprite.texture), V3{sprite.center, 0.f}, sprite.Model(), sprite.color);
        }
        if (instances.empty()) return;
        const auto& buffer = uploads[slot].Write(device, next_view, instances);
        ++next_view;
        device.SetViewport(origin, extent);
        const MatrixRows canvas{
            edt::Vec4f{2.f / 1280.f, 0, 0, -1},
            edt::Vec4f{0, -2.f / 720.f, 0, 1},
            edt::Vec4f{0, 0, 0, 0},
            edt::Vec4f{0, 0, 0, 1}};
        const std::span<const Batch> draws{batches};
        DrawBatches(draws.first(solids), solid, projection.ClipRows(), buffer);
        DrawBatches(draws.subspan(solids), overlay, canvas, buffer);
        device.SetViewport({}, screen);
    }
};

rhi::Requirements Renderer::Requirements()
{
    rhi::Requirements requirements;
    requirements[rhi::Feature::Depth] = true;
    return requirements;
}

Renderer::Renderer(klvk::Application& app, Path content) : impl_(std::make_unique<Impl>(app, std::move(content))) {}
Renderer::~Renderer() = default;
void Renderer::InvalidateScene() noexcept
{
    // Graphics retains submitted resources until their frame finishes.
    impl_->scenes.clear();
}
void Renderer::Draw(const Frame& frame, V2 origin, V2 extent)
{
    impl_->Draw(frame, origin, extent);
}
}  // namespace keke
