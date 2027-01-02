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
            "keke_snake_example_editor_extension",
            TypeId::Create("C60517F2-2FFC-443F-B188-7150AAF59F8B"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Extension>(); }
};
}  // namespace
std::unique_ptr<EditorExtension> Make_keke_snake_example_editor_extension()
{
    return std::make_unique<Extension>();
}
}  // namespace keke
