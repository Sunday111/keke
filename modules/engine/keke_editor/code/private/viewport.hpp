#pragma once

#include <keke_klvk/renderer.hpp>
#include <kiki/dock_space.hpp>
#include <kiki/ui.hpp>
#include <klvk/application.hpp>
#include <klvk/ui/registered_ui_texture.hpp>
#include <list>

#include "scene_camera.hpp"

namespace keke
{
class Viewport
{
public:
    using Size = edt::Vec2<std::uint32_t>;
    static constexpr std::string_view Name = "Viewport";
    explicit Viewport(unsigned number = 1)
        : number(number),
          id(number == 1 ? std::string(Name) : "Viewport " + std::to_string(number))
    {
    }
    unsigned number;
    std::string id;
    uint64_t used{}, draw_count{};
    bool temporary{}, close{}, changed{}, previously_visible{};
    [[nodiscard]] bool GameView() const { return game || temporary; }
    SceneCamera camera;
    kiki::ImageRegion image;
    kiki::Rect canvas;
    bool game = false;
    void Attach(klvk::Application& app);
    void Layout(kiki::Context& ui, bool can_close);
    void Render(Renderer& renderer, const Frame* frame, bool playing, std::uint64_t tick);
    void Overlay(const kiki::DrawList& draws);
    [[nodiscard]] bool Visible() const { return image.clip.size.Min() > 0; }
    [[nodiscard]] Size Resolution() const { return size_; }

private:
    friend class Viewports;
    struct Surface
    {
        klvk::rhi::Texture target;
        std::unique_ptr<klvk::RegisteredUiTexture> registration;
    };
    std::optional<klvk::rhi::Graphics> gpu_;
    Surface surface_;
    Size size_{};
    std::optional<Size> fixed_, override_;
    std::string error_;
    void Resize(Size size);
    void Capture(std::uint64_t tick, bool playing);
};

class Viewports
{
public:
    kiki::DockSpace dock{"editor"};
    std::list<Viewport> items;
    uint64_t draws{};
    Viewports();
    void Attach(klvk::Application& app);
    void Add(kiki::Context& ui);
    void Reset(kiki::Context& ui, bool playing);
    void Begin(kiki::Context& ui, bool playing);
    void Resolve(kiki::Context& ui);
    void FinishInput(kiki::Context& ui);
    bool Load(kiki::Context& ui, std::string_view layout);
    [[nodiscard]] std::string Save() const;
    [[nodiscard]] bool Changed();
    Viewport* Find(std::string_view id);
    Viewport* InputView();
    [[nodiscard]] bool TakeTransfer() { return std::exchange(transfer_, false); }

private:
    klvk::Application* app_{};
    unsigned next_ = 2;
    uint64_t clock_{};
    bool playing_{}, dirty_{}, transfer_{}, starting_{}, grant_{};
    Viewport* focus_{};
    Viewport& Create(unsigned number);
    void Focus(Viewport* view);
    void Play(kiki::Context& ui);
};
}  // namespace keke
