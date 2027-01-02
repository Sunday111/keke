#include <keke_editor/extension.hpp>
namespace keke
{
namespace
{
class Extension final : public EditorExtension
{
public:
    static constexpr auto ReflectType()
    {
        return refl::StaticClassTypeInfo<Extension>(
            "keke_twinforge_example_editor_extension",
            TypeId::Create("FCD962EF-36EA-4DB1-B3F1-D1A47B9A7545"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Extension>(); }
};
}  // namespace
std::unique_ptr<EditorExtension> Make_keke_twinforge_example_editor_extension()
{
    return std::make_unique<Extension>();
}
}  // namespace keke
