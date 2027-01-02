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
            "keke_emberwing_example_editor_extension",
            TypeId::Create("AF286D7C-6490-4ECC-9F67-AC144F02C87A"));
    }
    [[nodiscard]] TypeId GetTypeId() const noexcept override { return TypeIdOf<Extension>(); }
};
}  // namespace
std::unique_ptr<EditorExtension> Make_keke_emberwing_example_editor_extension()
{
    return std::make_unique<Extension>();
}
}  // namespace keke
