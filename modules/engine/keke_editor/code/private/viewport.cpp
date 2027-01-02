#include "viewport.hpp"

#include <fstream>
#include <klvk/events/event_listener.hpp>
#include <klvk/events/window_events.hpp>
#include <klvk/kiki/renderer.hpp>
#include <limits>
#include <nlohmann/json.hpp>
#include <set>

namespace keke
{
namespace
{
constexpr auto reattach = "Reattach viewport";
}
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
        next.registration = std::make_unique<klvk::RegisteredUiTexture>(
            gpu_->GetApplication().GetUiRenderer(),
            next.target,
            klvk::UiSampler{.minification = klvk::UiSampler::Filter::Linear, .wide_minification = true});
        surface_.registration.reset();
        surface_ = std::move(next);
    }
    size_ = size;
}

void Viewport::Layout(kiki::Context& ui, CommandContext context)
{
    auto& views = context.editor.Views();
    context.view = number;
    context.detached = window != nullptr;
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
    if (views.items.size() > 1)
    {
        ui.SameLine();
        views.commands.Button(ui, context, "close-view", "X");
    }
    const bool native = gpu_ && gpu_->GetApplication().CanOpenWindows();
    if (native)
    {
        if (ui.Available().x() >= 225 * ui.Scale()) ui.SameLine();
        views.commands.Button(ui, context, window ? "reattach" : "detach");
    }
    if (!native || ui.Available().x() >= 390 * ui.Scale()) ui.SameLine();
    if (ui.Button("Fit")) requested.reset();
    ui.SameLine();
    if (ui.Button("720p")) requested = Size{1280, 720};
    if (ui.Available().x() >= (native ? 175.f : 265.f) * ui.Scale()) ui.SameLine();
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

unsigned Viewports::Next()
{
    if (next_ == std::numeric_limits<unsigned>::max()) next_ = 2;
    while (Find("Viewport " + std::to_string(next_))) ++next_;
    return next_;
}

void Viewports::Add(kiki::Context& ui)
{
    auto& view = Create(Next());
    view.game = true;
    // Prefer a side dock without a visible view. Restore any displaced tab before trying the next dock.
    for (auto side : {kiki::Dock::Right, kiki::Dock::Left, kiki::Dock::Center})
    {
        dock.Redock(ui, view.id, side);
        const auto hidden = std::ranges::find_if(
            items,
            [&](const auto& other) { return !other.window && other.Visible() && !dock.Visible(other.id); });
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
    if (std::ranges::any_of(items, [](const auto& view) { return view.window != nullptr; }))
    {
        reset_ = true;
        return;
    }
    Focus(nullptr);
    for (auto& view : items) Close(ui, view);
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
    if (std::ranges::any_of(
            items,
            [&](const Viewport& view)
            { return view.game && (view.window ? view.window->Drawable() : MainDrawable() && dock.Visible(view.id)); }))
    {
        return;
    }
    auto& last = *std::ranges::max_element(items, {}, &Viewport::used);
    if (last.window)
    {
        last.window->Restore();
    }
    else
    {
        dock.Select(ui, last.id);
    }
    last.temporary = !last.game;
}

void Viewports::Begin(kiki::Context& ui, bool playing)
{
    for (auto it = items.begin(); it != items.end();)
    {
        auto& view = *it;
        if (!view.window && std::exchange(view.close, false) && items.size() > 1)
        {
            if (focus_ == &view) Focus(nullptr);
            Close(ui, view);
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
    if (focus_ && app_ && app_->CanOpenWindows() &&
        !(focus_->window ? focus_->window : &app_->GetWindow())->HasInputFocus())
    {
        return nullptr;
    }
    return focus_ && focus_->Visible() && focus_->GameView() && !focus_->close ? focus_ : nullptr;
}

void Viewports::Resolve(kiki::Context& main)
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
            if (Native())
            {
                auto& host = chosen->window ? *chosen->window : app_->GetWindow();
                if (!host.HasInputFocus()) host.Restore();
                chosen->Ui(main).Focus(0);
            }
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
        auto& ui = view.Ui(main);
        if (main.HasModal() ||
            (app_ && app_->CanOpenWindows() && !(view.window ? view.window : &app_->GetWindow())->HasInputFocus()))
        {
            if (focus_ == &view) transfer_ = true;
            view.camera.CancelDrag();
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
    if (std::exchange(grant_, false) && playing_ && InputView() && !ui.HasModal() && !ui.WantsText())
    {
        focus_->Ui(ui).Focus(0);
    }
}

bool Viewports::Changed()
{
    bool changed = dock.TakeLayoutChange() || dirty_;
    if (changed) RememberDocks();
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
    // Redock only the copy. Keep live tab selection and focus untouched.
    auto restored = dock;
    for (const auto& view : items)
    {
        if (view.close) continue;
        if (view.window)
        {
            restored.Register(view.id, view.home);
        }
        else if (dock.Location(view.id) == kiki::Dock::Floating)
        {
            kiki::Context scratch;
            restored.Redock(scratch, view.id, view.home);
        }
    }
    return "views1 " + views.dump() + "\n" + restored.SaveLayout();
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
        if (dock.LoadLayout(layout.substr(end + 1)))
        {
            RememberDocks();
            return true;
        }
    }
    catch (const std::exception&)
    {
    }
    Reset(ui, false);
    return false;
}

void Viewports::RememberDocks()
{
    for (auto& view : items)
    {
        if (view.window) continue;
        const auto side = dock.Location(view.id);
        if (side != kiki::Dock::Floating) view.home = side;
    }
}

void Viewports::Close(kiki::Context& ui, Viewport& view)
{
    if (view.window)
    {
        view.focus_loss_.Reset();
        app_->CloseWindow(*view.window);
        view.window = nullptr;
    }
    else
    {
        dock.Remove(ui, view.id);
    }
}

void Viewports::Detach(Viewport& view)
{
    // All native hosts share the same UI texture registry. Keep the old target
    // until the first successful Fit resize in the destination.
    auto& window = app_->OpenWindow("Keke / " + view.id, {800, 520});
    try
    {
        view.focus_loss_ = window.GetEventManager().AddEventListener(
            klvk::events::EventListener<klvk::events::OnFocusLost>::PtrFromFunctions(
                [this, &view](const auto&)
                {
                    if (focus_ == &view) transfer_ = true;
                    view.camera.CancelDrag();
                }));
        dock.Remove(app_->GetUi(), view.id);
    }
    catch (...)
    {
        view.focus_loss_.Reset();
        app_->CloseWindow(window);
        throw;
    }
    view.window = &window;
    view.camera.CancelDrag();
    transfer_ = true;
    dirty_ = true;
}

void Viewports::Return(Viewport& view)
{
    auto& ui = app_->GetUi();
    dock.Register(view.id, kiki::Dock::Center);
    dock.Redock(ui, view.id, view.home);
    Close(ui, view);
    view.direct = false;
    view.camera.CancelDrag();
    transfer_ = true;
    dirty_ = true;
    app_->GetWindow().Restore();
}

void Viewports::BetweenFrames()
{
    if (!app_) return;
    auto& ui = app_->GetUi();
    if (ui.HasModal()) return;
    if (std::exchange(reset_, false))
    {
        for (auto& view : items)
        {
            if (view.window) Return(view);
        }
        Reset(ui, playing_);
        return;
    }
    for (auto it = items.begin(); it != items.end();)
    {
        auto& view = *it;
        const bool native_close = view.window && view.window->ShouldClose();
        if (view.window && (view.close || (native_close && view.direct)) && items.size() > 1)
        {
            if (focus_ == &view) Focus(nullptr);
            Close(ui, view);
            it = items.erase(it);
            dirty_ = true;
            continue;
        }
        if (view.window && (native_close || view.close || view.move_host))
        {
            view.close = view.move_host = false;
            Return(view);
        }
        else if (std::exchange(view.move_host, false))
        {
            try
            {
                Detach(view);
            }
            catch (const std::exception& ex)
            {
                if (!app_->GetWindow().HasInputFocus()) app_->GetWindow().Restore();
                if (playing_ && focus_ == &view) ui.Focus(0);
                failure_ = ex.what();
            }
        }
        ++it;
    }
    if (std::exchange(open_, false))
    {
        auto& view = Create(Next());
        view.game = view.direct = true;
        try
        {
            Detach(view);
        }
        catch (const std::exception& ex)
        {
            dock.Remove(ui, view.id);
            items.pop_back();
            if (!app_->GetWindow().HasInputFocus()) app_->GetWindow().Restore();
            failure_ = ex.what();
        }
    }
}

void Viewports::WindowControls(const CommandContext& context)
{
    auto& ui = context.main;
    if (!app_ || !app_->CanOpenWindows()) return;
    commands.Button(ui, context, "new-window");
    ui.SameLine();
    if (std::ranges::any_of(items, [](const auto& view) { return view.window != nullptr; }))
    {
        if (ui.Button("Reattach")) ui.OpenModal(reattach);
        ui.SameLine();
    }
    if (!failure_.empty())
    {
        ui.Text(failure_, ui.Get(kiki::style::Invalid));
        ui.SameLine();
        if (ui.Button("Dismiss")) failure_.clear();
        ui.SameLine();
    }
}

void Viewports::ReattachModal(CommandContext context)
{
    auto& ui = context.main;
    if (ui.BeginModal(reattach))
    {
        for (auto& view : items)
        {
            if (!view.window) continue;
            context.view = view.number;
            context.detached = true;
            commands.Button(ui, context, "reattach", view.id);
            if (view.move_host)
            {
                ui.CloseModal();
                break;
            }
        }
        if (ui.Button("Cancel")) ui.CloseModal();
        ui.EndModal();
    }
}

void Viewports::DrawWindows(const CommandContext& context)
{
    auto& main = context.main;
    for (auto& view : items)
    {
        if (!view.window || !view.window->Drawable()) continue;
        auto& ui = view.window->GetUi();
        ui.SetStyleOverride(main.StyleOverride());
        kiki::Style style;
        style.Set(kiki::style::FontSize, 14.f).Set(kiki::style::ButtonPadding, 7.f);
        auto scope = ui.WithStyle(style);
        ui.BeginWindow(
            view.id,
            {.position = {}, .size = ui.Size(), .minimum = {}, .fixed = true, .title = false, .save = false});
        ui.BeginDisabled(main.HasModal());
        const bool opening = view.direct && !view.size_.Min();
        view.Layout(ui, context);
        if (opening && !view.close)
        {
            if (view.Visible())
            {
                view.used = ++clock_;
                Focus(&view);
            }
            else if (!view.error_.empty())
            {
                failure_ = view.error_;
                view.close = true;
                app_->GetWindow().Restore();
            }
        }
        ui.EndDisabled();
        ui.EndWindow();
    }
}

Viewport* Viewports::Target(unsigned number)
{
    auto it = std::ranges::find(items, number, &Viewport::number);
    return it == items.end() ? nullptr : &*it;
}
kiki::Context* Viewports::Focused(kiki::Context& main)
{
    if (!app_ || !app_->CanOpenWindows()) return &main;
    for (auto& view : items)
    {
        if (view.window && view.window->Drawable() && view.window->HasInputFocus()) return &view.window->GetUi();
    }
    return MainDrawable() && app_->GetWindow().HasInputFocus() ? &main : nullptr;
}
}  // namespace keke
