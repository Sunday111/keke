#include <algorithm>
#include <cmath>
#include <keke_import/obj.hpp>
#include <keke_klvk/projection.hpp>
#include <keke_klvk/renderer.hpp>
#include <klvk/application.hpp>
#include <klvk/filesystem/filesystem.hpp>
#include <klvk/kiki/renderer.hpp>
#include <klvk/mesh/procedural_mesh_generator.hpp>
#include <klvk/rhi/graphics.hpp>
#include <klvk/rhi/vertex_stream.hpp>
#include <limits>
#include <map>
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
        {
            if (plane.Dot(center) + std::abs(plane.Dot(x)) + std::abs(plane.Dot(y)) + std::abs(plane.Dot(z)) < 0)
            {
                return false;
            }
        }
        return true;
    }
};

Geometry Upload(rhi::Graphics& device, std::span<const ObjVertex> vertices, std::span<const u32> indices)
{
    Geometry geometry{
        .vertices = device.CreateBuffer(rhi::BufferUsage::Vertex, vertices.size_bytes()),
        .indices = device.CreateBuffer(rhi::BufferUsage::Index, indices.size_bytes()),
        .count = static_cast<u32>(indices.size())};
    for (const auto& vertex : vertices)
    {
        for (size_t axis = 0; axis != 3; ++axis)
        {
            geometry.bounds[axis] = std::max(geometry.bounds[axis], std::abs(vertex.position[axis]));
        }
    }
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
        vertices.push_back(
            {.position = cube.vertices[i] * 0.5f, .normal = cube.normals[i], .uv = cube.texture_coordinates[i]});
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
        vertices.push_back(
            {.position = V3{quad.vertices[i] * 0.5f, 0.f}, .normal = {}, .uv = quad.texture_coordinates[i]});
    }
    return Upload(device, vertices, quad.indices);
}

rhi::Pipeline MakePipeline(rhi::Graphics& device, const Path& shaders, rhi::Depth depth, rhi::Target target)
{
    return device.CreatePipeline({
        .vertex = shaders / "scene.vert.slang",
        .fragment = shaders / "scene.frag.slang",
        .bindings =
            {{.binding = 0, .stride = sizeof(ObjVertex), .instance = false},
             {.binding = 1, .stride = sizeof(Instance), .instance = true}},
        .attributes =
            {{.location = 0,
              .binding = 0,
              .format = rhi::VertexFormat::Float3,
              .offset = offsetof(ObjVertex, position)},
             {.location = 1, .binding = 0, .format = rhi::VertexFormat::Float3, .offset = offsetof(ObjVertex, normal)},
             {.location = 2, .binding = 0, .format = rhi::VertexFormat::Float2, .offset = offsetof(ObjVertex, uv)},
             {.location = 3, .binding = 1, .format = rhi::VertexFormat::Float3, .offset = offsetof(Instance, center)},
             {.location = 4, .binding = 1, .format = rhi::VertexFormat::Float3, .offset = offsetof(Instance, x)},
             {.location = 5, .binding = 1, .format = rhi::VertexFormat::Float3, .offset = offsetof(Instance, y)},
             {.location = 6, .binding = 1, .format = rhi::VertexFormat::Float3, .offset = offsetof(Instance, z)},
             {.location = 7, .binding = 1, .format = rhi::VertexFormat::Float4, .offset = offsetof(Instance, color)}},
        .textures = 1,
        .constant_bytes = sizeof(MatrixRows),
        .depth = depth,
        .blend = klvk::rhi::Blend::Straight,
        .target = target,
    });
}

void Hud(kiki::Context& ui, kiki::Context& defaults, const Frame& frame, kiki::Rect canvas, const ViewTransform& view)
{
    const auto& [origin, extent] = canvas;
    const V2 scale{extent.x() / 1280, extent.y() / 720};
    const float font_scale = std::clamp(scale.Min(), .6f, 2.f);
    defaults.PushFontScale(font_scale);
    const float height = defaults.LineHeight();
    defaults.PopFontScale();
    const float pixels = defaults.Get(kiki::style::FontSize) * font_scale;
    // Match Graphics::SetViewport's pixel-centre scissor without snapping text positions.
    const auto edge = [](V2 p)
    {
        return V2{std::ceil(p.x() - .5f), std::ceil(p.y() - .5f)};
    };
    const V2 start = edge(origin);
    const V2 size = edge(origin + extent) - start;
    if (size.Min() < 1) return;
    auto style = ui.WithStyle(
        kiki::Style{}
            .Set(kiki::style::Panel, {.r = 0, .g = 0, .b = 0, .a = 0})
            .Set(kiki::style::WindowPadding, 0.f)
            .Set(kiki::style::LineHeight, 1.f)
            .Set(kiki::style::RowGap, 0.f)
            .Set(kiki::style::FontSize, 1.f / ui.Scale()));
    if (ui.BeginWindow(
            "###game-hud",
            {.position = start,
             .size = size,
             .minimum = {1, 1},
             .fixed = true,
             .title = false,
             .save = false,
             .reset = true}))
    {
        ui.PushFontScale(pixels / ui.Pixels(kiki::style::FontSize));
        auto channel = [](float x)
        {
            return static_cast<uint8_t>(std::clamp(x, 0.f, 1.f) * 255.f);
        };
        for (auto& label : frame.labels)
        {
            const auto point = view.Project(label.position);
            auto c = label.color;
            ui.DrawText(
                {.position = origin + V2{point.x() * scale.x(), point.y() * scale.y()}, .size = {extent.x(), height}},
                label.text,
                {.r = channel(c[0]), .g = channel(c[1]), .b = channel(c[2]), .a = channel(c[3])});
        }
        ui.PopFontScale();
    }
    ui.EndWindow();
}
struct Batch
{
    const Geometry* geometry;
    const rhi::Texture* texture;
    u32 first;
    u32 count;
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
    struct Pass
    {
        rhi::Pipeline solid, overlay;
        Pass(rhi::Graphics& gpu, const Path& path, rhi::Target target)
            : solid(MakePipeline(gpu, path, rhi::Depth::Less, target)),
              overlay(MakePipeline(gpu, path, rhi::Depth::Always, target))
        {
        }
    };
    std::optional<Pass> display, offscreen;
    kiki::Context hud;
    rhi::VertexStream uploads{device};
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
        display.emplace(device, shaders, rhi::Target::Display);
        hud.SetDefaultStyle(app.GetUi().DefaultStyle());
        hud.SetFont(app.GetUiRenderer());
    }

    ~Impl() { device.WaitIdle(); }

    static Path Resolve(const Resources& resources, const Path& relative)
    {
        const auto root = std::filesystem::canonical(resources.directory);
        const auto path = std::filesystem::canonical(root / relative);
        const auto suffix = path.lexically_relative(root);
        if (relative.is_absolute() || suffix.empty() || *suffix.begin() == "..")
        {
            throw std::runtime_error("Asset outside game content directory: " + relative.string());
        }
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
            batches.push_back(
                {.geometry = &mesh, .texture = &texture, .first = static_cast<u32>(instances.size()), .count = 0});
        }
        instances.push_back({.center = center, .x = axes.x, .y = axes.y, .z = axes.z, .color = color});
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

    void Draw(const Frame& frame, V2 origin, V2 extent, V2 screen, const Pass& pass, const ViewTransform& view)
    {
        const V2 end = origin + extent;
        if (!(origin.x() >= -0.5f && origin.y() >= -0.5f && extent.x() > 0 && extent.y() > 0 &&
              end.x() <= screen.x() + 0.5f && end.y() <= screen.y() + 0.5f))
        {
            return;
        }
        origin.x() = std::max(0.f, origin.x());
        origin.y() = std::max(0.f, origin.y());
        extent.x() = std::min(extent.x(), screen.x() - origin.x());
        extent.y() = std::min(extent.y(), screen.y() - origin.y());
        if (extent.x() <= 0.f || extent.y() <= 0.f || (frame.boxes.empty() && frame.sprites.empty())) return;
        if (frame.boxes.size() + frame.sprites.size() > std::numeric_limits<u32>::max())
        {
            throw std::length_error("Too many instances");
        }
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
        const Projection projection(frame, origin, extent, view);
        const Frustum frustum(projection.ClipRows());
        for (const Box& box : frame.boxes)
        {
            auto& resources = resourcesFor(box.asset_root);
            const Geometry& mesh = Mesh(resources, box.mesh);
            const auto axes = box.Model();
            if (frustum.Visible(mesh, box, axes))
            {
                Add(mesh, Texture(resources, box.texture), box.center, axes, box.color);
            }
        }
        const auto solids = batches.size();
        for (const Sprite& sprite : frame.sprites)
        {
            auto& resources = resourcesFor(sprite.asset_root);
            auto center = sprite.center;
            auto model = sprite.Model();
            if (sprite.line != LineAxis::None)
            {
                const size_t axis = sprite.line == LineAxis::Horizontal ? 1 : 0;
                if (sprite.size.Min() <= 0 || view.zoom <= 0) continue;
                const double span = axis == 0 ? 1280 : 720;
                const auto pixels = static_cast<double>(extent[axis]);
                const auto zoom = static_cast<double>(view.zoom);
                const double projected = double{center[axis]} * zoom + double{view.offset[axis]};
                const double pixel = double{origin[axis]} + projected * pixels / span;
                const double width = std::max(1.0, std::round(double{sprite.size[axis]} * zoom * pixels / span));
                const double snapped = std::floor(pixel - width * .5 + .5) + width * .5;
                const double units = span / (pixels * zoom);
                center[axis] += static_cast<float>((snapped - pixel) * units);
                auto& across = axis == 0 ? model.x : model.y;
                across[axis] = static_cast<float>(width * units);
            }
            Add(quad, Texture(resources, sprite.texture), V3{center, 0.f}, model, sprite.color);
        }
        if (instances.empty()) return;
        const auto& buffer = uploads.Upload(std::as_bytes(std::span{instances}));
        device.SetViewport(origin, extent);
        const MatrixRows canvas{
            edt::Vec4f{2.f * view.zoom / 1280.f, 0, 0, view.offset.x() / 640.f - 1},
            edt::Vec4f{0, -2.f * view.zoom / 720.f, 0, 1 - view.offset.y() / 360.f},
            edt::Vec4f{0, 0, 0, 0},
            edt::Vec4f{0, 0, 0, 1}};
        const std::span<const Batch> draws{batches};
        DrawBatches(draws.first(solids), pass.solid, projection.ClipRows(), buffer);
        DrawBatches(draws.subspan(solids), pass.overlay, canvas, buffer);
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
    impl_->Draw(frame, origin, extent, impl_->app.GetUi().Size(), *impl_->display, {});
}
void Renderer::Display(const Frame& frame, kiki::Rect canvas, const ViewTransform& view)
{
    if (canvas.size.Min() <= 0) return;
    auto& s = *impl_;
    s.Draw(frame, canvas.position, canvas.size, s.app.GetUi().Size(), *s.display, view);
    Hud(s.app.GetUi(), s.hud, frame, canvas, view);
}
void Renderer::DrawTarget(const Frame& frame, const rhi::Texture& target, const ViewTransform& view)
{
    const V2 size = target.Size().Cast<float>();
    if (size.Min() <= 0) return;
    const auto canvas = FitCanvas(size);
    auto& s = *impl_;
    if (!s.offscreen) s.offscreen.emplace(s.device, s.app.GetShaderDir() / "keke", rhi::Target::RGBA8Depth);
    s.device.RenderTarget(
        target,
        {Background.x(), Background.y(), Background.z(), 1.f},
        false,
        [&] { s.Draw(frame, canvas.position, canvas.size, size, *s.offscreen, view); });
    if (frame.labels.empty()) return;
    s.hud.BeginFrame(size, 0);
    Hud(s.hud, s.hud, frame, canvas, view);
    auto& ui = s.app.GetUiRenderer();
    ui.UploadTarget(s.hud.EndFrame(), target);
    s.device.RenderTarget(target, {}, true, [&] { ui.Render(); });
}
}  // namespace keke
