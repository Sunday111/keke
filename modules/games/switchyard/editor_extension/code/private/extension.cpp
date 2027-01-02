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
            "keke_switchyard_example_editor_extension",
            TypeId::Create("57F7A4E8-E990-4667-BD1E-A618A1D1BD17"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Extension>(); }
};
}  // namespace
std::unique_ptr<EditorExtension> Make_keke_switchyard_example_editor_extension()
{
    return std::make_unique<Extension>();
}
}  // namespace keke
