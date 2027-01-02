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
            "keke_drift_orchard_example_editor_extension",
            TypeId::Create("12E9F749-A404-491F-9850-D9E4B3F0353A"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Extension>(); }
};
}  // namespace
std::unique_ptr<EditorExtension> Make_keke_drift_orchard_example_editor_extension()
{
    return std::make_unique<Extension>();
}
}  // namespace keke
