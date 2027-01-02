#include "viewport.hpp"

#include <fstream>
#include <klvk/kiki/renderer.hpp>
#include <limits>
#include <nlohmann/json.hpp>

namespace keke
{
void Viewport::Attach(klvk::Application& app)
{
    gpu_.emplace(app);
    if (const auto* config = app.GetRunApplicationConfig(); config && config->contains("viewport_size"))
    {
        const auto& size = config->at("viewport_size");
        if (size.is_array() && size.size() == 2 &&
            std::ranges::all_of(
                size,
                [](const auto& n)
                { return n.is_number_unsigned() && n > 0 && n <= std::numeric_limits<std::uint32_t>::max(); }))
        {
            fixed_ = Size{size.at(0).get<std::uint32_t>(), size.at(1).get<std::uint32_t>()};
        }
        else
        {
            error_ = "Invalid viewport size";
        }
    }
}

void Viewport::Resize(Size size)
{
    if (size.Min() == 0) throw std::invalid_argument("Invalid viewport size");
    if (size == size_) return;
    if (gpu_)
    {
        Surface next;
        next.target = gpu_->CreateTarget(size, klvk::rhi::Target::RGBA8Depth);
        gpu_->RenderTarget(next.target, {}, false, [] {});
        next.registration =
            std::make_unique<klvk::RegisteredUiTexture>(gpu_->GetApplication().GetUiRenderer(), next.target);
        surface_.registration.reset();
        surface_ = std::move(next);
    }
    size_ = size;
}

void Viewport::Layout(kiki::Context& ui, bool playing)
{
    auto requested = fixed_;
    ui.BeginDisabled(playing);
    const auto mode = [&](std::string_view title, bool value)
    {
        kiki::Style style;
        if ((game || playing) == value) style.Set(kiki::style::Field, ui.Get(kiki::style::Accent));
        auto scope = ui.WithStyle(style);
        if (ui.Button(title)) game = value;
    };
    mode("Scene", false);
    ui.SameLine();
    mode("Game", true);
    ui.EndDisabled();
    ui.SameLine();
    if (ui.Button("Fit")) requested.reset();
    ui.SameLine();
    if (ui.Button("720p")) requested = Size{1280, 720};
    ui.SameLine();
    if (ui.Button("1080p")) requested = Size{1920, 1080};
    if (!error_.empty()) ui.Text(error_, ui.Get(kiki::style::Invalid));
    const auto available = ui.Available();
    if (available.Min() < 1) return;
    try
    {
        Resize(requested.value_or(available.Cast<std::uint32_t>()));
        error_.clear();
        fixed_ = requested;
    }
    catch (const std::exception& ex)
    {
        error_ = ex.what();
        if (size_.Min() == 0)
        {
            fixed_.reset();
            if (!requested) return;
            try
            {
                Resize(available.Cast<std::uint32_t>());
            }
            catch (const std::exception&)
            {
                return;
            }
        }
    }
    auto size = size_.Cast<float>();
    const auto extent = fixed_ || !error_.empty() ? size * (available / size).Min() : size;
    image = ui.Image(surface_.registration ? surface_.registration->GetId() : kiki::TextureId{}, extent);
    canvas = MapCanvas(size, image.bounds);
}

void Viewport::Render(Renderer& renderer, const Frame* frame, bool playing, std::uint64_t tick)
{
    if (!Visible()) return;
    if (frame)
    {
        renderer.DrawTarget(*frame, surface_.target, playing || game ? ViewTransform{} : camera.Pose(*frame));
    }
    else
    {
        gpu_->RenderTarget(surface_.target, {0, 0, 0, 1}, false, [] {});
    }
    Capture(tick, playing);
}

void Viewport::Overlay(const kiki::DrawList& draws)
{
    if (draws.empty()) return;
    auto& renderer = gpu_->GetApplication().GetUiRenderer();
    renderer.UploadTarget(draws, surface_.target);
    gpu_->RenderTarget(surface_.target, {}, true, [&] { renderer.Render(); });
}

void Viewport::Capture(std::uint64_t tick, bool playing)
{
    const auto& app = gpu_->GetApplication();
    const auto* config = app.GetRunApplicationConfig();
    if (!config || !config->contains("viewport_captures")) return;
    for (const auto& request : config->at("viewport_captures"))
    {
        if (request.at("frame") != app.GetFrameId() + 1) continue;
        const auto path = request.at("path").get<std::string>();
        // llvmpipe can still be filling tiles when reading back a non-current draw framebuffer.
        if (app.IsOpenGL()) gpu_->WaitIdle();
        gpu_->CaptureTarget(
            surface_.target,
            [path, tick, playing, bounds = image.bounds, opengl = app.IsOpenGL()](
                const klvk::rhi::Graphics::Capture& shot)
            {
                std::ofstream file(path, std::ios::binary);
                file.exceptions(std::ios::failbit | std::ios::badbit);
                file << "P6\n" << shot.size.x() << ' ' << shot.size.y() << "\n255\n";
                std::vector<std::uint8_t> row(shot.size.x() * 3);
                for (std::size_t y = 0; y < shot.size.y(); ++y)
                {
                    for (std::size_t x = 0; x < shot.size.x(); ++x)
                    {
                        std::copy_n(shot.rgba.data() + 4 * (y * shot.size.x() + x), 3, row.data() + 3 * x);
                    }
                    file.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size()));
                }
                file.close();
                std::ofstream meta(path + ".json");
                meta.exceptions(std::ios::failbit | std::ios::badbit);
                meta << nlohmann::json{
                    {"view", Name},
                    {"api", opengl ? "opengl" : "vulkan"},
                    {"frame", shot.frame},
                    {"tick", tick},
                    {"playing", playing},
                    {"size", {shot.size.x(), shot.size.y()}},
                    {"bounds", {bounds.position.x(), bounds.position.y(), bounds.size.x(), bounds.size.y()}}};
                meta.close();
            });
    }
}
}  // namespace keke
