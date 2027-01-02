#include "viewport.hpp"

#include <fstream>
#include <klvk/kiki/renderer.hpp>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>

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
            override_ = Size{size.at(0).get<std::uint32_t>(), size.at(1).get<std::uint32_t>()};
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

void Viewport::Layout(kiki::Context& ui, bool can_close)
{
    auto requested = override_ ? override_ : fixed_;
    const auto original = requested;
    const bool was_game = GameView();
    const auto mode = [&](std::string_view title, bool value)
    {
        kiki::Style style;
        if (GameView() == value) style.Set(kiki::style::Field, ui.Get(kiki::style::Accent));
        auto scope = ui.WithStyle(style);
        if (ui.Button(title))
        {
            temporary = false;
            game = value;
            changed = true;
        }
    };
    mode("Scene", false);
    ui.SameLine();
    mode("Game", true);
    if (was_game != GameView()) camera.CancelDrag();
    if (can_close)
    {
        ui.SameLine();
        close = ui.Button("X");
    }
    ui.SameLine();
    if (ui.Button("Fit")) requested.reset();
    ui.SameLine();
    if (ui.Button("720p")) requested = Size{1280, 720};
    if (ui.Available().x() >= 265 * ui.Scale()) ui.SameLine();
    if (ui.Button("1080p")) requested = Size{1920, 1080};
    if (!error_.empty()) ui.Text(error_, ui.Get(kiki::style::Invalid));
    const auto available = ui.Available();
    if (available.Min() < 1) return;
    try
    {
        Resize(requested.value_or(available.Cast<std::uint32_t>()));
        error_.clear();
        if (requested != original)
        {
            changed = true;
            override_.reset();
            fixed_ = requested;
        }
    }
    catch (const std::exception& ex)
    {
        error_ = ex.what();
        if (size_.Min() == 0)
        {
            if (override_)
            {
                override_.reset();
            }
            else
            {
                fixed_.reset();
            }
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
    const auto extent = override_ || fixed_ || !error_.empty() ? size * (available / size).Min() : size;
    image = ui.Image(surface_.registration ? surface_.registration->GetId() : kiki::TextureId{}, extent);
    canvas = MapCanvas(size, image.bounds);
}

void Viewport::Render(Renderer& renderer, const Frame* frame, bool playing, std::uint64_t tick)
{
    if (!Visible()) return;
    if (frame)
    {
        renderer.DrawTarget(*frame, surface_.target, GameView() ? ViewTransform{} : camera.Pose(*frame));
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
        if (request.value("view", std::string(Name)) != id) continue;
        const auto path = request.at("path").get<std::string>();
        // llvmpipe can still be filling tiles when reading back a non-current draw framebuffer.
        if (app.IsOpenGL()) gpu_->WaitIdle();
        gpu_->CaptureTarget(
            surface_.target,
            [path,
             tick,
             playing,
             bounds = image.bounds,
             opengl = app.IsOpenGL(),
             view = id,
             draws = draw_count,
             game_view = GameView()](const klvk::rhi::Graphics::Capture& shot)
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
                    {"view", view},
                    {"game", game_view},
                    {"api", opengl ? "opengl" : "vulkan"},
                    {"frame", shot.frame},
                    {"tick", tick},
                    {"draws", draws},
                    {"playing", playing},
                    {"size", {shot.size.x(), shot.size.y()}},
                    {"bounds", {bounds.position.x(), bounds.position.y(), bounds.size.x(), bounds.size.y()}}};
                meta.close();
            });
    }
}

Viewports::Viewports()
{
    items.emplace_back(1);
}

Viewport& Viewports::Create(unsigned number)
{
    auto& view = items.emplace_back(number);
    dock.Register(view.id, kiki::Dock::Center);
    if (app_) view.Attach(*app_);
    next_ = std::max(next_, number + 1);
    return view;
}

void Viewports::Attach(klvk::Application& app)
{
    app_ = &app;
    for (auto& view : items) view.Attach(app);
}

Viewport* Viewports::Find(std::string_view id)
{
    auto it = std::ranges::find(items, id, &Viewport::id);
    return it == items.end() ? nullptr : &*it;
}

void Viewports::Focus(Viewport* view)
{
    if (focus_ != view)
    {
        transfer_ = true;
        focus_ = view;
    }
}

void Viewports::Add(kiki::Context& ui)
{
    if (next_ == std::numeric_limits<unsigned>::max()) next_ = 2;
    while (Find("Viewport " + std::to_string(next_))) ++next_;
    auto& view = Create(next_);
    view.game = true;
    // Prefer a side dock without a visible view. Restore any displaced tab before trying the next dock.
    for (auto side : {kiki::Dock::Right, kiki::Dock::Left, kiki::Dock::Center})
    {
        dock.Redock(ui, view.id, side);
        const auto hidden =
            std::ranges::find_if(items, [&](const auto& other) { return other.Visible() && !dock.Visible(other.id); });
        if (hidden == items.end() || side == kiki::Dock::Center) break;
        dock.Select(ui, hidden->id);
    }
    view.used = ++clock_;
    Focus(&view);
    grant_ = true;
    dirty_ = true;
}

void Viewports::Reset(kiki::Context& ui, bool playing)
{
    Focus(nullptr);
    for (auto& view : items) dock.Remove(ui, view.id);
    const auto camera = items.size() == 1 ? items.front().camera : SceneCamera{};
    items.clear();
    next_ = 2;
    auto& view = Create(1);
    view.camera = camera;
    view.camera.CancelDrag();
    dock.Reset();
    if (playing) Play(ui);
    dirty_ = true;
}

void Viewports::Play(kiki::Context& ui)
{
    starting_ = true;
    if (std::ranges::any_of(items, [&](const Viewport& view) { return view.game && dock.Visible(view.id); })) return;
    auto& last = *std::ranges::max_element(items, {}, &Viewport::used);
    dock.Select(ui, last.id);
    last.temporary = !last.game;
}

void Viewports::Begin(kiki::Context& ui, bool playing)
{
    for (auto it = items.begin(); it != items.end();)
    {
        auto& view = *it;
        if (std::exchange(view.close, false) && items.size() > 1)
        {
            if (focus_ == &view) Focus(nullptr);
            dock.Remove(ui, view.id);
            it = items.erase(it);
            dirty_ = true;
            continue;
        }
        view.previously_visible = view.Visible();
        view.image = {};
        view.canvas = {};
        if (!playing) view.temporary = false;
        ++it;
    }
    if (playing && !playing_) Play(ui);
    playing_ = playing;
}

Viewport* Viewports::InputView()
{
    return focus_ && focus_->Visible() && focus_->GameView() && !focus_->close ? focus_ : nullptr;
}

void Viewports::Resolve(kiki::Context& ui)
{
    // Selection alone does not guarantee the panel has room for an image.
    if (std::exchange(starting_, false))
    {
        Viewport* chosen{};
        grant_ = true;
        for (auto& view : items)
        {
            view.temporary = false;
            if (!view.Visible() || view.close) continue;
            if (!chosen || std::pair{view.game, view.used} > std::pair{chosen->game, chosen->used}) chosen = &view;
        }
        if (chosen)
        {
            chosen->temporary = !chosen->game;
            chosen->used = ++clock_;
            Focus(chosen);
        }
    }
    for (auto& view : items)
    {
        if (!view.Visible() || view.close)
        {
            view.camera.CancelDrag();
            if (focus_ == &view) Focus(nullptr);
            continue;
        }
        const bool camera_input =
            !view.GameView() && view.canvas.Contains(ui.MousePosition()) &&
            ui.ImageContains(view.image, ui.MousePosition()) && !ui.WantsText() && !ui.IsActive() && !ui.HasModal() &&
            (std::abs(ui.Scroll().y()) >= .001f || ui.KeyPressed(kiki::Key::Home) || ui.KeyPressed(kiki::Key::F));
        if (camera_input || (!view.previously_visible &&
                             (ui.KeyPressed(kiki::Key::Space) || ui.KeyPressed(kiki::Key::Enter) ||
                              ui.MouseClicked(kiki::ButtonId::Left) || ui.MouseReleasePosition(kiki::ButtonId::Left))))
        {
            view.used = ++clock_;
        }
        auto pressed = [&](kiki::ButtonId button)
        {
            return ui.ImagePressed(view.image, button) && view.canvas.Contains(ui.MousePressPosition(button));
        };
        if (view.changed || pressed(kiki::ButtonId::Left) ||
            (!ui.MouseDown(kiki::ButtonId::Left) &&
             (pressed(kiki::ButtonId::Right) || pressed(kiki::ButtonId::Middle))))
        {
            view.used = ++clock_;
            Focus(view.GameView() ? &view : nullptr);
            grant_ = true;
        }
        if (view.GameView()) view.camera.CancelDrag();
    }
}

void Viewports::FinishInput(kiki::Context& ui)
{
    // Let Kiki consume the activation key before releasing the button to gameplay.
    if (std::exchange(grant_, false) && playing_ && InputView() && !ui.HasModal() && !ui.WantsText()) ui.Focus(0);
}

bool Viewports::Changed()
{
    bool changed = dock.TakeLayoutChange() || dirty_;
    dirty_ = false;
    for (auto& view : items) changed |= std::exchange(view.changed, false) || view.close;
    return changed;
}

std::string Viewports::Save() const
{
    nlohmann::json views = nlohmann::json::array();
    for (const auto& view : items)
    {
        if (view.close) continue;
        auto& entry = views.emplace_back(nlohmann::json{{"id", view.number}, {"game", view.game}});
        if (view.fixed_) entry["size"] = {view.fixed_->x(), view.fixed_->y()};
    }
    return "views1 " + views.dump() + "\n" + dock.SaveLayout();
}

bool Viewports::Load(kiki::Context& ui, std::string_view layout)
{
    // Register after the permanent panels on both first launch and restore so tab order is stable.
    dock.Register(items.front().id, kiki::Dock::Center);
    if (layout.empty()) return true;
    if (!layout.starts_with("views1 "))
    {
        if (!dock.LoadLayout(layout)) return false;
        dock.Redock(ui, items.front().id, kiki::Dock::Center);
        dirty_ = true;
        return true;
    }
    try
    {
        const auto end = layout.find('\n');
        if (end == layout.npos) return false;
        const auto data = nlohmann::json::parse(layout.substr(7, end - 7));
        if (!data.is_array() || data.empty()) return false;
        std::set<unsigned> ids;
        for (const auto& entry : data)
        {
            const auto& id = entry.at("id");
            if (!entry.at("game").is_boolean()) return false;
            if (entry.contains("size"))
            {
                const auto& size = entry.at("size");
                if (!size.is_array() || size.size() != 2 ||
                    !std::ranges::all_of(
                        size,
                        [](const auto& n)
                        { return n.is_number_unsigned() && n > 0 && n <= std::numeric_limits<uint32_t>::max(); }))
                {
                    return false;
                }
            }
            if (!id.is_number_unsigned() || id == 0 || id >= std::numeric_limits<unsigned>::max() ||
                !ids.insert(id.get<unsigned>()).second)
            {
                return false;
            }
        }
        dock.Remove(ui, items.front().id);
        items.clear();
        for (const auto& entry : data)
        {
            auto& view = Create(entry.at("id").get<unsigned>());
            view.game = entry.at("game").get<bool>();
            if (entry.contains("size"))
            {
                const auto& size = entry.at("size");
                view.fixed_ = Viewport::Size{size.at(0).get<uint32_t>(), size.at(1).get<uint32_t>()};
            }
        }
        if (dock.LoadLayout(layout.substr(end + 1))) return true;
    }
    catch (const std::exception&)
    {
    }
    Reset(ui, false);
    return false;
}
}  // namespace keke
