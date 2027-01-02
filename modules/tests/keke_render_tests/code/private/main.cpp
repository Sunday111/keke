#include <array>
#include <clip/command.hpp>
#include <edt/functional/on_scope_leave.hpp>
#include <iostream>
#include <keke_klvk/projection.hpp>
#include <keke_klvk/renderer.hpp>
#include <keke_scene/visuals.hpp>
#include <keke_scene_assets/resolver.hpp>
#include <klvk/application.hpp>
#include <klvk/filesystem/filesystem.hpp>
#include <klvk/image/image_decoder.hpp>
#include <klvk/rhi/vertex_stream.hpp>
#include <klvk_rhi/policy.hpp>
#include <optional>
#include <random>
#include <stdexcept>

namespace keke::tests
{
namespace
{
namespace fs = std::filesystem;

void Require(bool condition, const char* diagnostic)
{
    if (!condition) throw std::runtime_error(diagnostic);
}

void CheckVisuals(Frame& frame, const fs::path& root, const AssetId& texture, const AssetId& model)
{
    Scene scene;
    scene.objects.resize(3);
    auto& group = scene.objects[0];
    group.id = "group";
    group.position = {1, 2, 0};
    group.enabled = false;
    auto& sprite = scene.objects[1];
    sprite.parent = group.id;
    sprite.id = "badge";
    sprite.position = {-5, -5, 0};
    sprite.visual = Visual{
        .kind = VisualKind::Sprite,
        .asset = {},
        .scale = {2, 1, 1},
        .rotation = 0.5f,
        .tint = {1, 1, 1, 1},
        .asset_id = texture};
    auto& mesh = scene.objects[2];
    mesh.parent = group.id;
    mesh.id = "mesh";
    mesh.position = {-5, -2, 0};
    mesh.visual = Visual{
        .kind = VisualKind::Mesh,
        .asset = {},
        .scale = {3, 3, 3},
        .rotation = 0.2f,
        .tint = {1, 1, 1, 1},
        .asset_id = model};
    const auto paths = ResolveVisualAssets(scene, root);
    Require(paths.at(1) == "moved/blue.ppm" && paths.at(2) == "moved/panel.obj", "ID did not follow source");
    AppendVisuals(frame, scene, root, nullptr, paths);
    Require(frame.sprites.size() == 3 && frame.boxes.size() == 3, "Inactive child still visible");
    group.enabled = true;
    AppendVisuals(frame, scene, root, nullptr, paths);
    Require(frame.sprites.size() == 4 && frame.boxes.size() == 4, "Missing visuals");
    const auto& badge = frame.sprites.back();
    Require(
        badge.center == V2{320, 600} && badge.size == V2{160, 80} && badge.angle < 0.f,
        "Incorrect sprite transform");
    Require(frame.boxes.back().center == V3{-4, 0, 0} && frame.boxes.back().yaw > 0.f, "Incorrect mesh transform");
    group.scale = {2, 3, 1};
    group.rotation = {.xyz = {0, 0, 1}, .w = 1};
    Frame transformed;
    AppendVisuals(transformed, scene, root, nullptr, paths);
    sprite.visual->asset_id.reset();
    const auto& rotated = transformed.sprites.front();
    Require((rotated.center - SpritePosition({16, -8, 0})).Length() < .001f, "Parent rotation lost");
    Require(std::abs(rotated.Model().x.y() + 320.f * std::cos(.5f)) < .001f, "Sprite axes lost");
    Require((transformed.boxes.front().center - V3{7, -8, 0}).Length() < .001f, "Mesh position lost");
    for (const char* rejected : {"../image.ppm", "/root.png", "mesh.obj", "icons/./file.png"})
    {
        sprite.visual->asset = rejected;
        try
        {
            ValidateVisual(*sprite.visual);
        }
        catch (const std::invalid_argument&)
        {
            continue;
        }
        throw std::runtime_error("Unexpected sprite asset accepted");
    }
}

class RenderTest final : public klvk::Application
{
public:
    explicit RenderTest(fs::path content) : content_(std::move(content)) {}

private:
    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override { return Renderer::Requirements(); }

    void Initialize() override
    {
        klvk::Application::Initialize();
        renderer_ = std::make_unique<Renderer>(*this, content_);
        graphics_.emplace(*this);
        stream_.emplace(*graphics_);
        Catalogue catalogue(content_ / "level");
        texture_.value = catalogue.Import("blue.ppm").id;
        model_.value = catalogue.Import("panel.obj").id;
        catalogue.Move(texture_.value, "moved/blue.ppm");
        catalogue.Move(model_.value, "moved/panel.obj");
    }

    void Tick() override
    {
        const auto slot = GetFrameInFlightIndex();
        std::array<std::byte, 2048> bytes{};
        const auto& first = stream_->Upload(std::span{bytes}.first(32));
        const auto& second = stream_->Upload(std::span{bytes}.first(warmed_[slot] ? 32u : bytes.size()));
        Require(
            &first != &second && first.Size() >= 32 && second.Size() >= bytes.size(),
            "Concurrent uploads lost storage or capacity");
        warmed_[slot] = true;
        Frame frame{};
        frame.boxes.push_back({.center = {0, 0, 0}, .size = {3, 3, 3}, .color = {0, 1, 1, 1}, .yaw = 0.4f});
        frame.boxes.push_back(
            {.center = {4, 0, 0},
             .size = {3, 3, 3},
             .color = {1, 0, 0, 1},
             .yaw = 0.f,
             .texture = {},
             .mesh = "panel.obj"});
        frame.boxes.push_back({.center = {0, 5, -4}, .size = {3, 3, 3}, .color = {1, 0, 0, 1}});
        frame.sprites.push_back({.center = {150, 150}, .size = {180, 180}, .color = {1, 0, 0, 1}});
        frame.sprites.push_back(
            {.center = {290, 150}, .size = {180, 180}, .color = {1, 1, 1, 1}, .angle = 0.4f, .texture = "blue.ppm"});
        frame.sprites.push_back({.center = {440, 150}, .size = {180, 180}, .color = {0, 1, 0, 1}});

        CheckVisuals(frame, content_ / "level", texture_, model_);
        frame.sprites.push_back(
            {.center = {1030, 150},
             .size = {150, 150},
             .color = {1, 1, 1, 1},
             .angle = 0.f,
             .texture = "quadrants.ppm"});
        // Same geometry and texture, so the translucent sprite is a second instance in the same draw.
        frame.sprites.push_back({.center = {900, 500}, .size = {100, 100}, .color = {1, 0, 0, 1}});
        frame.sprites.push_back({.center = {900, 500}, .size = {100, 100}, .color = {0, 1, 0, 0.5f}});
        const V2 offset{50, 70};
        const V2 size{550, 300};
        const Projection projection{frame, offset, size};
        const V3 vertex{5.5f, 0.f, 1.5f};
        const V2 pixel = projection.Project(vertex).value();
        Require(
            (projection.Ray(pixel) - (vertex - frame.eye).Normalized()).Length() < 1.e-4f,
            "Invalid perspective ray");
        Require(projection.Pick(frame.boxes, projection.Project({0, 0, 0}).value()) == 0, "Expected nearest box");
        Require(!projection.Pick(frame.boxes, {0, 0}), "Picked outside the view");
        renderer_->Draw(frame, offset, size);
        if (++tick_ == 5)
        {
            klvk::Filesystem::WriteFile(
                content_ / "level" / "moved/blue.ppm",
                klvk::AsBytes("P6\n1 1\n255\n\377\001\377"));
            Require(
                Catalogue(content_ / "level").Import("moved/blue.ppm").id == texture_.value,
                "Reimport changed identity");
            renderer_->InvalidateScene();
        }
        frame.boxes[0].color = {1, 0, 1, 1};
        renderer_->Draw(frame, {630, 100}, {300, 200});
        Frame inset;
        inset.sprites.push_back({.center = {640, 360}, .size = {1280, 720}, .color = {1, 1, 0, 1}});
        renderer_->Draw(inset, {4.75f, 4.75f}, {12, 12});
    }

    std::optional<klvk::rhi::Graphics> graphics_;
    std::optional<klvk::rhi::VertexStream> stream_;
    std::array<bool, kFramesInFlight> warmed_{};
    AssetId texture_, model_;
    u32 tick_ = 0;
    fs::path content_;
    std::unique_ptr<Renderer> renderer_;
};

std::array<bool, 3> Sample(const klvk::rhi::Graphics::Capture& image, edt::Vec2<u32> pixel)
{
    const auto index = 4u * (pixel.y() * image.size.x() + pixel.x());
    return std::array{image.rgba.at(index) > 100, image.rgba.at(index + 1) > 100, image.rgba.at(index + 2) > 100};
}

void CheckCorners(const klvk::rhi::Graphics::Capture& image, u32 bar)
{
    if (bar)
    {
        for (u32 x = 0; x < image.size.x(); ++x)
        {
            for (auto y : {bar - 1, image.size.y() - bar})
            {
                Require(Sample(image, {x, y}) == std::array{false, false, false}, "Content leaked into letterbox");
            }
        }
    }
    for (auto x : {0u, image.size.x() - 1})
    {
        for (auto y : {bar, image.size.y() - 1 - bar})
        {
            Require(Sample(image, {x, y}) == std::array{x != 0, y != bar, true}, "Canvas corner clipped or misplaced");
        }
    }
}

using Size = edt::Vec2<u32>;
using Capture = klvk::rhi::Graphics::Capture;

void CheckGrid(const Capture& image, const ViewTransform& view)
{
    const auto canvas = FitCanvas(image.size.Cast<float>());
    const auto scale = canvas.size / V2{1280, 720};
    const auto project = [&](V2 p)
    {
        return canvas.position + view.Project(p) * scale;
    };
    const auto middle = project({640, 360});
    const auto ink = std::array{true, true, true};
    const auto cover = middle.Cast<u32>();
    Require(Sample(image, cover) == std::array{false, false, true}, "Sprite did not cover grid");
    for (size_t axis : {0u, 1u})
    {
        const auto along = 1 - axis;
        const int count = axis == 0 ? 11 : 6;
        for (int i = -count; i <= count; ++i)
        {
            const auto thickness = i == count ? 4.f : 1.f;
            const auto width = std::max(1.f, std::round(scale[axis] * view.zoom * thickness));
            const float center = middle[axis] + static_cast<float>(i) * 40.f * scale[axis] * view.zoom;
            Size probe{};
            probe[along] = static_cast<u32>(middle[along] + 20 * scale[along] * view.zoom);
            probe[axis] = static_cast<u32>(center) - 3;
            while (probe[axis] < static_cast<u32>(center) + 2 && Sample(image, probe) != ink) ++probe[axis];
            const auto first = probe[axis];
            const auto last = first + static_cast<u32>(width);
            Require(std::abs(static_cast<float>(first) + width * .5f - center) <= .5001f, "Missing or displaced line");
            if (i != count && (image.size == Size{1280, 720} || image.size == Size{896, 504}))
            {
                Require(first == static_cast<u32>(center), "Inconsistent line spacing");
            }
            probe[axis] = last;
            Require(Sample(image, probe) != ink, "Line too wide");
            for (u32 n = 0; n < image.size[along]; ++n)
            {
                Size p{};
                p[along] = n;
                const float pos = static_cast<float>(n) + .5f;
                const bool inside = pos >= canvas.position[along] && pos < canvas.position[along] + canvas.size[along];
                if (i == 0 && std::abs(pos - middle[along]) < 12 * scale[along] * view.zoom + 1) continue;
                for (p[axis] = first; p[axis] < last; ++p[axis])
                {
                    Require((Sample(image, p) == ink) == inside, "Grid discontinuity or clipping error");
                }
            }
        }
    }
}

class GridTest final : public klvk::Application
{
public:
    explicit GridTest(Size size) : size_(size) {}
    Capture image;
    bool second_checked{};

private:
    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override { return Renderer::Requirements(); }
    void Initialize() override
    {
        klvk::Application::Initialize();
        SetClearColor(Renderer::Background);
        renderer_.emplace(*this);
        target_ = device_.CreateTarget(size_, klvk::rhi::Target::RGBA8Depth);
        second_ = device_.CreateTarget({803, 601}, klvk::rhi::Target::RGBA8Depth);
        frame_.HorizontalLine({}, 0, {});
        frame_.VerticalLine({}, 1, {}, -1);
        Require(frame_.sprites.empty(), "Empty line submitted");
        for (int x = 200; x < 1080; x += 40)
        {
            frame_.VerticalLine({static_cast<float>(x), 360}, 2000, {1, 1, 1, 1});
        }
        for (int y = 120; y < 600; y += 40)
        {
            frame_.HorizontalLine({640, static_cast<float>(y)}, 2000, {1, 1, 1, 1});
        }
        frame_.VerticalLine({1080, 360}, 2000, {1, 1, 1, 1}, 4);
        frame_.HorizontalLine({640, 600}, 2000, {1, 1, 1, 1}, 4);
        frame_.sprites.push_back({.center = {640, 360}, .size = {24, 24}, .color = {0, 0, 1, 1}});
        frame_.sprites.push_back(
            {.center = {80, 60}, .size = {0, 20}, .color = {1, 0, 0, 1}, .line = LineAxis::Vertical});
        frame_.sprites.push_back({.center = {80, 60}, .size = {.1f, 20}, .color = {1, 0, 0, 1}});
    }
    void BeforeSwapchainRender() override
    {
        const ViewTransform view{.offset = {93.25f, 48.5f}, .zoom = .85f};
        renderer_->DrawTarget(frame_, second_, view);
        device_.CaptureTarget(
            second_,
            [this, view](const Capture& shot)
            {
                CheckGrid(shot, view);
                second_checked = true;
            });
        renderer_->DrawTarget(frame_, target_);
        device_.CaptureTarget(target_, [this](Capture shot) { image = std::move(shot); });
    }
    void Tick() override { renderer_->Display(frame_, FitCanvas(GetUi().Size())); }
    Frame frame_;
    klvk::rhi::Graphics device_{*this};
    Size size_;
    klvk::rhi::Texture target_, second_;
    std::optional<Renderer> renderer_;
};

void CompareGrid(klvk::rhi::Backend backend, const fs::path& dir)
{
    for (auto size : {Size{1042, 586}, Size{896, 504}, Size{1280, 720}, Size{1920, 1080}, Size{853, 619}})
    {
        klvk::RunArguments args;
        args.api = backend;
        auto& run = args.config.emplace();
        run.presentation = klvk::Presentation::Offscreen;
        run.framebuffer_size = size;
        run.exit.frame = 1;
        const auto path = dir / (std::to_string(size.x()) + ".png");
        run.captures.push_back({.frame = 1, .time_ns = {}, .path = path, .include_ui = true});
        GridTest app(size);
        app.RunWithArguments(std::move(args));
        Require(app.image.size == size && app.second_checked, "Missing grid capture");
        CheckGrid(app.image, {});
        if (size.x() == 1280)
        {
            for (auto x : {79u, 80u})
            {
                Require(!Sample(app.image, {x, 60})[0], "Empty line or subpixel rectangle expanded");
            }
        }
        std::vector<u8> encoded;
        klvk::Filesystem::ReadFile(path, encoded);
        const auto screen = klvk::DecodeImage(encoded, klvk::PixelFormat::RGBA8);
        Require(screen && screen->size == size, "Missing grid display");
        for (size_t i = 0; i < app.image.rgba.size(); ++i)
        {
            if (i % 4 != 3) Require(screen->pixels[i] == app.image.rgba[i], "Grid display and target differ");
        }
    }
}

class ImageTest final : public klvk::Application
{
public:
    std::array<klvk::rhi::Graphics::Capture, 3> images{};
    bool large_checked{}, corners_checked{};

private:
    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override { return Renderer::Requirements(); }
    void Initialize() override
    {
        klvk::Application::Initialize();
        SetClearColor(Renderer::Background);
        renderer_.emplace(*this);
        GetUi().SetScale(1.7f);
        GetUi().SetStyleOverride(kiki::Style{}.Set(kiki::style::FontSize, 48.f).Set(kiki::style::RowGap, 8.f));
        target_ = device_.CreateTarget({840, 600}, klvk::rhi::Target::RGBA8Depth);
        large_ = device_.CreateTarget({1920, 1080}, klvk::rhi::Target::RGBA8Depth);
    }
    void BeforeSwapchainRender() override
    {
        frame_ = {};
        const auto index = GetFrameId();
        if (index != 0)
        {
            frame_.boxes.push_back({.center = {0, 0, 0}, .size = {3, 3, 3}, .color = {0, 1, 1, 1}});
            frame_.boxes.push_back({.center = {0, 5, -4}, .size = {3, 3, 3}, .color = {1, 0, 0, 1}});
        }
        if (index != 1)
        {
            frame_.sprites.push_back(
                {.center = {100.f + static_cast<float>(index) * 100.f, 100}, .size = {80, 80}, .color = {1, 0, 0, 1}});
            frame_.sprites.push_back(
                {.center = {100.f + static_cast<float>(index) * 100.f, 100},
                 .size = {60, 60},
                 .color = {0, 1, 0, .5f}});
        }
        if (index == 0)
        {
            for (float x : {0.f, 1280.f})
            {
                for (float y : {0.f, 720.f})
                {
                    frame_.sprites.push_back({.center = {x, y}, .size = {32, 32}, .color = {x / 1280, y / 720, 1, 1}});
                }
            }
        }
        frame_.labels.push_back({.position = {36, 300}, .text = "View " + std::to_string(index)});
        frame_.labels.push_back({.position = {240, 708}, .text = "MMMMMMMMM"});
        if (index == 0)
        {
            renderer_->DrawTarget(frame_, large_);
            device_.CaptureTarget(
                large_,
                [this](const klvk::rhi::Graphics::Capture& image)
                {
                    CheckCorners(image, 0);
                    corners_checked = true;
                });
        }
        const auto eye = frame_.eye;
        {
            renderer_->DrawTarget(frame_, target_);
            device_.CaptureTarget(
                target_,
                [this](klvk::rhi::Graphics::Capture image) { images.at(image.frame - 1) = std::move(image); });
            if (index == 2)
            {
                const ViewTransform view{.eye = V3{12, -3, 0}, .target = {0, 4, 0}, .offset = {80, 0}, .zoom = 2};
                const Projection projection(frame_, {}, {1920, 1080}, view);
                const auto point = projection.Project({0, 0, 0}).value();
                Require(std::abs(point.x() - 960) > 200, "Alternate camera must move box");
                Require(
                    projection.ProjectSprite({300, 100}) == V2{1020, 300} &&
                        projection.UnprojectSprite({1020, 300}) == V2{300, 100},
                    "Sprite round trip");
                renderer_->DrawTarget(frame_, large_, view);
                device_.CaptureTarget(
                    large_,
                    [this, point](const klvk::rhi::Graphics::Capture& image)
                    {
                        const auto marker = 4u * (300u * 1920u + 1020u);
                        Require(
                            image.rgba.at(marker) > 100 && image.rgba.at(marker + 1) > 100,
                            "Large target sprite transform");
                        const auto box = 4u * (static_cast<u32>(point.y()) * 1920u + static_cast<u32>(point.x()));
                        Require(
                            image.rgba.at(box + 1) > 100 && image.rgba.at(box + 2) > 100,
                            "Alternate camera missed box");
                        large_checked = true;
                    });
            }
        }
        Require(
            frame_.eye == eye && frame_.target == V3{} && frame_.labels.front().position == V2{36, 300},
            "Mutated frame");
    }
    void Tick() override { renderer_->Display(frame_, FitCanvas({840, 600})); }
    Frame frame_;
    klvk::rhi::Graphics device_{*this};
    klvk::rhi::Texture target_, large_;
    std::optional<Renderer> renderer_;
};

void CompareImages(klvk::rhi::Backend backend, const fs::path& dir)
{
    for (float h : {730.f, 800.f})
    {
        auto wide = FitCanvas({1600, h});
        Require(CanvasPoint(wide, {800, 0}).has_value() && !CanvasPoint(wide, {800, h}), "Wide canvas edges");
    }
    const auto canvas = MapCanvas({640, 480}, {.position = {5, 7}, .size = {320, 240}});
    Require(
        CanvasPoint(canvas, {5, 37}) == V2{} && CanvasPoint(canvas, {165, 127}) == V2{640, 360},
        "Canvas origin or scale");
    Require(
        !CanvasPoint(canvas, {5, 36}) && !CanvasPoint(canvas, {325, 127}) && !CanvasPoint(canvas, {5, 217}),
        "Canvas bars");
    klvk::RunArguments arguments;
    arguments.api = backend;
    auto& run = arguments.config.emplace();
    run.presentation = klvk::Presentation::Offscreen;
    run.framebuffer_size = edt::Vec2<u32>{840, 600};
    run.clock.fixed_step_ns = 16'666'667;
    run.exit.frame = 3;
    for (u64 i = 1; i <= 3; ++i)
    {
        run.captures.push_back(
            {.frame = i, .time_ns = {}, .path = dir / (std::to_string(i) + ".png"), .include_ui = true});
    }
    ImageTest app;
    app.RunWithArguments(std::move(arguments));
    Require(app.large_checked && app.corners_checked, "Large capture missing");
    CheckCorners(app.images.front(), 64);
    for (const auto& image : app.images)
    {
        Require(image.size == edt::Vec2<u32>{840, 600}, "Target size");
        const bool box = image.frame > 1;
        Require(Sample(image, {420, 300}) == std::array{false, box, box}, "Default camera depth");
        const bool first = image.frame == 1, last = image.frame == 3;
        Require(
            Sample(image, {65, 129}) == std::array{first, first, false} &&
                Sample(image, {196, 129}) == std::array{last, last, false},
            "Moving marker");

        std::vector<u8> encoded;
        klvk::Filesystem::ReadFile(dir / (std::to_string(image.frame) + ".png"), encoded);
        auto screen = klvk::DecodeImage(encoded, klvk::PixelFormat::RGBA8);
        Require(screen && screen->size == image.size, "Display size");
        bool hud = false;
        for (size_t i = 0; i < image.rgba.size(); ++i)
        {
            if (i % 4 == 3)
            {
                Require(image.rgba[i] == 255, "Target alpha");
            }
            else if (image.rgba[i] != screen->pixels[i])
            {
                throw std::runtime_error(
                    "Display and target differ at byte " + std::to_string(i) + " of frame " +
                    std::to_string(image.frame));
            }
            if (i / 4 / 840 >= 260 && i / 4 / 840 < 290 && i / 4 % 840 < 100 && image.rgba[i] > 150 && i % 4 != 3)
            {
                hud = true;
            }
        }
        Require(hud, "Missing HUD");
    }
}

void ExerciseRenderer(klvk::rhi::Backend backend, const fs::path& output)
{
    const auto dir = fs::temp_directory_path() / ("keke-render-" + std::to_string(std::random_device{}()));
    Require(fs::create_directory(dir), "Failed to reserve capture directory");
    auto cleanup = edt::OnScopeLeave(
        [&]
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        });
    klvk::Filesystem::WriteFile(dir / "panel.obj", klvk::AsBytes("v -0.5 0 0\nv 0.25 0 -0.5\nv 0.5 0 0.5\nf 1 2 3\n"));
    klvk::Filesystem::WriteFile(dir / "blue.ppm", klvk::AsBytes("P6\n1 1\n255\n\001\001\377"));
    klvk::Filesystem::WriteFile(
        dir / "quadrants.ppm",
        klvk::AsBytes(
            "P6\n2 2\n255\n"
            "\377\001\001\001\377\001"
            "\001\001\377\377\377\001"));
    fs::create_directory(dir / "level");
    fs::copy_file(dir / "panel.obj", dir / "level" / "panel.obj");
    klvk::Filesystem::WriteFile(dir / "level" / "blue.ppm", klvk::AsBytes("P6\n1 1\n255\n\377\377\001"));
    CompareImages(backend, dir);
    CompareGrid(backend, dir);
    const auto capture = dir / "shot.png";
    klvk::RunArguments args;
    args.api = backend;
    auto& run = args.config.emplace();
    run.presentation = klvk::Presentation::Offscreen;
    run.framebuffer_size = edt::Vec2<u32>{1000, 400};
    run.clock.fixed_step_ns = 16'666'667;
    run.captures.push_back({.frame = 5, .time_ns = {}, .path = capture, .include_ui = false});
    run.exit.frame = 5;
    RenderTest app(dir);
    app.RunWithArguments(std::move(args));
    Require(backend == klvk::rhi::Backend::Auto || app.GetBackend() == backend, "Graphics API selection ignored");

    if (!output.empty()) fs::copy_file(capture, output);
    std::vector<u8> encoded;
    klvk::Filesystem::ReadFile(capture, encoded);
    const auto image = klvk::DecodeImage(encoded, klvk::PixelFormat::RGBA8);
    Require(image && image->size == edt::Vec2<u32>{1000, 400}, "Invalid capture size");
    const auto sample = [&](edt::Vec2<u32> pixel)
    {
        const auto* channels = image->pixels.data() + 4 * (pixel.y() * image->size.x() + pixel.x());
        return std::array{channels[0] > 65, channels[1] > 65, channels[2] > 65};
    };
    const std::array yellow{true, true, false};
    Require(
        sample({5, 5}) == yellow && sample({16, 16}) == yellow && sample({4, 4}) != yellow &&
            sample({17, 17}) != yellow,
        "Fractional viewport misaligned");
    Require(sample({95, 125}) == std::array{true, false, false}, "Wrong first batch");
    Require(sample({170, 125}) == std::array{false, false, true}, "Wrong PPM texture");
    Require(sample({240, 125}) == std::array{false, true, false}, "Wrong last batch");
    Require(sample({476, 116}) == std::array{true, false, false}, "Wrong upper-left texel");
    Require(sample({508, 116}) == std::array{false, true, false}, "Wrong upper-right texel");
    Require(sample({476, 148}) == std::array{false, false, true}, "Wrong lower-left texel");
    Require(sample({508, 148}) == std::array{true, true, false}, "Wrong lower-right texel");
    Require(sample({437, 278}) == std::array{true, true, false}, "Missing alpha blend or second instance");
    Require(sample({325, 220}) == std::array{false, true, true}, "First view overwritten or bad depth test");
    Require(sample({405, 215}) == std::array{true, false, false}, "Missing OBJ triangle");
    Require(sample({188, 320}) == std::array{true, true, false}, "Scene asset shadowed by content asset");
    Require(sample({705, 267}) == std::array{true, false, true}, "Second view used stale scene asset after reload");
    Require(sample({780, 200}) == std::array{true, false, true}, "Missing second view");
}
}  // namespace

}  // namespace keke::tests

int main(int argc, char** argv)
{
    try
    {
        clip::Command command("keke_render_tests");
        command.Option("--api", "API", "Graphics backend (auto, vulkan or opengl)")
            .Option("--capture", "FILE", "Keep a copy of the PNG for inspection (requires a new file)");
        const auto args = command.Parse(argc, argv);
        if (!args.help.empty())
        {
            std::cout << args.help;
            return 0;
        }
        keke::tests::ExerciseRenderer(
            klvk::rhi::ParseBackend(args.Get("--api").value_or("auto")),
            args.Get("--capture").value_or(""));
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
