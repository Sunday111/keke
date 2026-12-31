#pragma once

#include <algorithm>
#include <format>
#include <keke_editor/editor.hpp>
#include <kiki/ui.hpp>
#include <klvk/rhi/backends.hpp>
#include <klvk_rhi/policy.hpp>

namespace keke
{
class RenderingPanel
{
    using Backend = klvk::rhi::Backend;
    using Policy = klvk::rhi::Policy;
    using Settings = klvk::rhi::RenderingSettings;
    static constexpr auto apply = "Apply rendering settings?";

public:
    explicit RenderingPanel(const std::filesystem::path& root) : file_(root / "rendering.json")
    {
        Reload();
        initial_ = saved_;
    }

    [[nodiscard]] bool IsDirty() const { return draft_ != saved_; }

    void Draw(
        kiki::Context& ui,
        const klvk::rhi::DeviceCapabilities& device,
        const klvk::rhi::Resolution& resolution,
        const klvk::rhi::Requirements& requirements,
        const Settings& session,
        std::string_view selected)
    {
        ui.Text("Rendering");
        ui.SameLine();
        ui.WrappedText(
            std::format(
                "Using {} on {} ({})",
                Name(device.backend),
                device.name,
                device.software ? "software" : "hardware"));
        if (invalid_) ui.WrappedText("Could not read rendering.json. Applying will replace the file.");
        if (!error_.empty()) ui.WrappedText(error_);
        if (session != initial_)
            ui.WrappedText(
                std::format(
                    "Temporary session settings use {}. Restart to use project defaults.",
                    Name(session.backend)));
        if (saved_ != initial_) ui.Text("Saved changes take effect on next launch.");
        const bool conflict = std::ranges::any_of(
            klvk::rhi::Features,
            [&](auto feature) { return requirements[feature] && draft_[feature] == Policy::Disabled; });
        ui.BeginDisabled(conflict || !Selectable(draft_.backend));
        if (ui.Button("Apply..."))
        {
            selection_ = selected;
            ui.OpenModal(apply);
        }
        ui.EndDisabled();
        ui.SameLine();
        if (ui.Button("Reload")) Reload();
        ui.SameLine();
        if (ui.Button("Defaults")) draft_ = {};
        if (IsDirty())
        {
            ui.SameLine();
            ui.Text("Unsaved settings");
        }
        ui.Separator();
        for (auto backend : {Backend::Auto, Backend::Vulkan, Backend::OpenGL})
        {
            if (backend != Backend::Auto) ui.SameLine();
            ui.BeginDisabled(!Selectable(backend));
            if (ui.Radio(Name(backend), draft_.backend == backend)) draft_.backend = backend;
            ui.EndDisabled();
        }
        if (!Selectable(draft_.backend))
            ui.WrappedText(
                std::format("This build does not include {}. Select auto or an available API.", Name(draft_.backend)));
        else if (const auto result = Resolve(device, draft_, requirements); !result.accepted)
            ui.WrappedText(
                std::format(
                    "Current device cannot use these settings. {} Launch with --klvk run --safe-graphics to recover.",
                    result.error));
        else if (IsBackendBuilt(Backend::Vulkan) && IsBackendBuilt(Backend::OpenGL))
            ui.WrappedText(
                "Auto prefers hardware and Vulkan within each device class. Explicit APIs require a matching device.");
        else
            ui.WrappedText(std::format("This build includes only {}.", Name(device.backend)));
        for (auto feature : klvk::rhi::Features)
        {
            ui.Separator();
            ui.PushId(Name(feature));
            ui.Text(Name(feature));
            for (auto policy : {Policy::Auto, Policy::Required, Policy::Disabled})
            {
                ui.SameLine();
                ui.BeginDisabled(requirements[feature] && policy == Policy::Disabled);
                if (ui.Radio(Name(policy), draft_[feature] == policy)) draft_[feature] = policy;
                ui.EndDisabled();
            }
            if (requirements[feature]) ui.Text("Required by this application");
            ui.WrappedText(Description(feature));
            ui.WrappedText(
                std::format(
                    "Current device {}. Session {} / {} ({})",
                    device[feature] ? "supported" : "unsupported",
                    Name(session[feature]),
                    resolution.Enabled(feature) ? "enabled" : "disabled",
                    resolution.Reason(feature)));
            ui.PopId();
        }
    }

    bool Confirm(kiki::Context& ui, Editor& editor, bool can_restart, bool other_drafts)
    {
        if (!ui.BeginModal(apply)) return false;
        if (invalid_) ui.WrappedText("The invalid settings file will be replaced.");
        if (editor.IsDirty()) ui.WrappedText("Restarting also saves your scene. Applying later leaves it open.");
        if (!can_restart) ui.WrappedText("Restart is available in an idle interactive editor.");
        if (other_drafts) ui.WrappedText("Restarting discards unsaved rendering settings in other scene directories.");
        ui.BeginDisabled(!can_restart);
        const bool restart = ui.Button(other_drafts ? "Save, Discard Other Settings and Restart" : "Save and Restart");
        ui.EndDisabled();
        const bool save = ui.Button("Apply on Next Launch");
        ui.SameLine();
        if (ui.Button("Cancel")) ui.CloseModal();
        ui.EndModal();
        if (!restart && !save) return false;
        ui.CloseModal();
        try
        {
            if ((invalid_ && std::filesystem::last_write_time(file_) != modified_) ||
                (!invalid_ && klvk::rhi::LoadSettings(file_) != saved_))
                throw std::runtime_error("Settings changed on disk. Reload before applying.");
            if (restart && editor.IsDirty() && !editor.Save())
                throw std::runtime_error("Could not save scene. Check Console before restarting.");
            klvk::rhi::SaveSettings(file_, draft_);
            saved_ = draft_;
            invalid_ = false;
            error_.clear();
            return restart;
        }
        catch (const std::exception& e)
        {
            error_ = e.what();
            return false;
        }
    }

    const std::string& Selection() const { return selection_; }

private:
    static constexpr bool Selectable(Backend backend) { return backend == Backend::Auto || IsBackendBuilt(backend); }

    void Reload()
    {
        try
        {
            saved_ = draft_ = klvk::rhi::LoadSettings(file_);
            error_.clear();
            invalid_ = false;
        }
        catch (const std::exception& e)
        {
            error_ = e.what();
            invalid_ = true;
            std::error_code ec;
            modified_ = std::filesystem::last_write_time(file_, ec);
        }
    }

    std::filesystem::path file_;
    std::filesystem::file_time_type modified_;
    Settings initial_, saved_, draft_;
    bool invalid_ = false;
    std::string error_, selection_;
};
}  // namespace keke
