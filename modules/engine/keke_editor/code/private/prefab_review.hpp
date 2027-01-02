#pragma once

#include <format>
#include <keke_scene/conflicts.hpp>
#include <kiki/ui.hpp>
#include <optional>

namespace keke
{
class PrefabDecisions
{
public:
    explicit PrefabDecisions(std::vector<PrefabConflict> conflicts) : conflicts_(std::move(conflicts)) {}

    [[nodiscard]] std::size_t Answered() const { return choices_.size(); }

    // A choice on a prefab can itself change the list of conflicts on its instances.
    // Replay only the confirmed prefix and never apply an old answer to a new field.
    [[nodiscard]] std::optional<Scene> Draw(
        kiki::Context& ui,
        kiki::Rect view,
        const std::filesystem::path& file,
        std::string_view revision,
        const SceneContext& context)
    {
        ui.BeginWindow(
            "##prefab-review",
            {.position = view.position,
             .size = view.size,
             .minimum = {},
             .fixed = true,
             .title = false,
             .save = false,
             .reset = true});
        ui.Text(
            std::format("Prefab conflicts    {} / {}", choices_.size(), conflicts_.size()),
            ui.Get(kiki::style::Heading));
        const bool complete = choices_.size() == conflicts_.size();
        std::optional<bool> choice;
        bool apply = false;
        if (complete)
            apply = ui.Button("Resolve conflicts");
        else
        {
            if (ui.Button("Keep local")) choice = true;
            ui.SameLine();
            if (ui.Button("Use inherited")) choice = false;
        }
        ui.SameLine();
        ui.BeginDisabled(Answered() == 0);
        const bool back = ui.Button("Back");
        ui.EndDisabled();
        ui.Separator();
        if (complete)
            ui.WrappedText("All fields reviewed. Resolve to edit the draft, then save to write the file.");
        else
        {
            const auto& conflict = conflicts_[choices_.size()];
            ui.WrappedText(conflict.field);
            ui.WrappedText("Base   " + conflict.base);
            ui.WrappedText("Inherited   " + conflict.inherited);
            ui.WrappedText("Local   " + conflict.local);
        }
        ui.EndWindow();
        if (!choice && !back && !apply) return {};
        auto answers = choices_;
        if (back) answers.pop_back();
        if (choice) answers.push_back(*choice);
        auto result = ReviewPrefabs(file, answers, revision, context);
        if (answers.size() > result.conflicts.size() || (apply && answers.size() != result.conflicts.size()))
            throw StaleRevision("Conflict list changed. Reload to review conflicts.");
        if (apply)
        {
            Validate(result.scene.value());
            return std::move(result.scene);
        }
        choices_ = std::move(answers);
        conflicts_ = std::move(result.conflicts);
        return {};
    }

private:
    std::vector<PrefabConflict> conflicts_;
    std::vector<bool> choices_;
};
}  // namespace keke
