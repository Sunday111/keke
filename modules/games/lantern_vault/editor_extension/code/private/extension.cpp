#include <keke_editor/extension.hpp>

#include "light_paths.hpp"
namespace keke
{
namespace
{
class Extension final : public EditorExtension
{
public:
    void Configure(Editor& editor) override { lantern_vault::RegisterPanels(editor); }
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Extension>(
            "keke_lantern_vault_example_editor_extension",
            TypeId::Create("2AA2C51A-6F0B-4D22-8EA8-11B7D4A8F017"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Extension>(); }
};
}  // namespace
std::unique_ptr<EditorExtension> Make_keke_lantern_vault_example_editor_extension()
{
    return std::make_unique<Extension>();
}
}  // namespace keke
