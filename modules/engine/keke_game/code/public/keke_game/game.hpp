#pragma once
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <edt/math/math.hpp>
#include <filesystem>
#include <functional>
#include <keke_transform/transform.hpp>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace keke
{
using V2 = edt::Vec2f;
using V3 = edt::Vec3f;
using Color = edt::Vec4f;
enum class VisualKind
{
    Sprite,
    Mesh
};

struct AssetId
{
    std::string value;
    bool operator==(const AssetId&) const = default;
};

inline void ValidateAssetId(std::string_view id)
{
    constexpr std::string_view nil = "00000000-0000-0000-0000-000000000000";
    if (id.size() != nil.size() || id == nil) throw std::invalid_argument("Invalid asset ID");
    for (std::size_t i = 0; i < id.size(); ++i)
        if (nil[i] == '-' ? id[i] != '-' : !std::string_view("0123456789abcdef").contains(id[i]))
            throw std::invalid_argument("Invalid asset ID");
}

struct Visual
{
    VisualKind kind = VisualKind::Sprite;
    std::filesystem::path asset{};
    V3 scale{1, 1, 1};
    float rotation = 0;
    Color tint{1, 1, 1, 1};
    std::optional<AssetId> asset_id{};
};

inline void ValidateVisual(const Visual& visual)
{
    if (visual.kind != VisualKind::Sprite && visual.kind != VisualKind::Mesh)
        throw std::invalid_argument("Unknown visual kind");
    for (std::size_t i = 0; i != 3; ++i)
        if (!std::isfinite(visual.scale[i]) || visual.scale[i] <= 0.f)
            throw std::invalid_argument("Visual scale must be positive and finite");
    if (!std::isfinite(visual.rotation)) throw std::invalid_argument("Visual rotation must be finite");
    for (std::size_t i = 0; i != 4; ++i)
        if (!(visual.tint[i] >= 0.f && visual.tint[i] <= 1.f))
            throw std::invalid_argument("Visual tint must contain values from zero to one");
    const auto& path = visual.asset;
    if (visual.asset_id)
    {
        if (!path.empty()) throw std::invalid_argument("A visual cannot specify both asset and asset_id");
        ValidateAssetId(visual.asset_id->value);
        return;
    }
    if (path.empty()) return;
    if (path.is_absolute() || path.string().contains('\0') || path.string().contains('\\'))
        throw std::invalid_argument("Expected a relative visual asset path");
    for (const auto& part : path)
        if (part == ".." || part == "." || part.empty()) throw std::invalid_argument("Invalid visual asset path");
    auto ext = path.extension().string();
    for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (visual.kind == VisualKind::Mesh && ext != ".obj") throw std::invalid_argument("A mesh requires an OBJ asset");
    if (visual.kind == VisualKind::Sprite && ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".ppm")
        throw std::invalid_argument("A sprite requires a PNG, JPEG or PPM asset");
}

struct SerializedComponent
{
    std::string data;
};
struct Object
{
    std::string id, name, parent;
    V3 position{};
    float speed = 2;
    bool enabled = true;
    std::map<std::string, float> properties;
    std::map<std::string, SerializedComponent> components{};
    std::optional<Visual> visual{};
    Quaternion rotation{};
    V3 scale{1, 1, 1};

    [[nodiscard]] TransformFrame LocalFrame() const
    {
        return TransformFrame::From(position, Basis::Rotation(rotation).Scaled(scale));
    }
};
struct SceneSource;
struct SceneBindings;
// Empty contexts contain no application-defined components.
using SceneContext = std::shared_ptr<const SceneBindings>;
struct Scene
{
    std::string name;
    std::vector<Object> objects;
    std::shared_ptr<const SceneSource> source{};
    SceneContext context{};
};
enum class Key
{
    W,
    A,
    S,
    D,
    Up,
    Down,
    Left,
    Right,
    Space,
    E,
    R,
    One,
    Two,
    Three,
    Four,
    M,
    G,
    RightCtrl,
    P,
    Mouse,
    Count
};
struct Input
{
    std::array<bool, static_cast<std::size_t>(Key::Count)> held{}, pressed{}, released{};
    V2 cursor{}, delta{};
    void Set(Key key, bool down)
    {
        auto i = static_cast<std::size_t>(key);
        if (held.at(i) == down) return;
        held[i] = down;
        (down ? pressed : released)[i] = true;
    }
    void ClearEdges()
    {
        pressed.fill(false);
        released.fill(false);
        delta = {};
    }
    bool Released(Key key) const { return released[static_cast<std::size_t>(key)]; }
    bool Down(Key key) const { return held[static_cast<std::size_t>(key)]; }
    bool Pressed(Key key) const { return pressed[static_cast<std::size_t>(key)]; }
};
enum class AssetRoot
{
    Content,
    Scene
};
struct Box
{
    V3 center, size;
    Color color;
    float yaw = 0;
    std::filesystem::path texture{}, mesh{};
    AssetRoot asset_root = AssetRoot::Content;
    Basis axes{};

    [[nodiscard]] Basis Model() const { return axes.Compose(Basis::Planar(yaw)).Scaled(size); }
};
enum class LineAxis
{
    None,
    Horizontal,
    Vertical
};
struct Sprite
{
    V2 center, size;
    Color color;
    float angle = 0;
    std::filesystem::path texture{};
    AssetRoot asset_root = AssetRoot::Content;
    V2 axis_x{1, 0}, axis_y{0, 1};
    LineAxis line = LineAxis::None;
    [[nodiscard]] Basis Model() const
    {
        return Basis{{axis_x, 0}, {axis_y, 0}, {0, 0, 1}}.Compose(Basis::Planar(angle)).Scaled({size, 1});
    }
};
struct Label
{
    V2 position;
    std::string text;
    Color color{1, 1, 1, 1};
};
struct Frame
{
    V3 eye{0, -10, 8}, target{};
    std::vector<Box> boxes;
    std::vector<Sprite> sprites;
    std::vector<Label> labels;
    std::filesystem::path scene_root{};

    void HorizontalLine(V2 center, float length, Color color, float thickness = 1)
    {
        if (length > 0 && thickness > 0)
        {
            sprites.push_back(
                {.center = center, .size = {length, thickness}, .color = color, .line = LineAxis::Horizontal});
        }
    }
    void VerticalLine(V2 center, float length, Color color, float thickness = 1)
    {
        if (length > 0 && thickness > 0)
        {
            sprites.push_back(
                {.center = center, .size = {thickness, length}, .color = color, .line = LineAxis::Vertical});
        }
    }
};
enum class Outcome
{
    Running,
    Won,
    Lost,
    Draw
};
struct Status
{
    Outcome outcome{};
    int score{};
    std::string message;
};
class Game
{
public:
    virtual ~Game() = default;
    virtual void Tick(const Input& input) = 0;
    virtual void Draw(Frame& frame) const = 0;
    virtual std::optional<V3> PositionOf(std::string_view) const { return std::nullopt; }
    virtual Status Inspect() const = 0;
};
enum class GameMode
{
    Play,
    Preview
};
using GameFactory = std::function<std::unique_ptr<Game>(const Scene&, std::uint64_t, GameMode)>;
inline std::unique_ptr<Game>
InstantiateGame(const GameFactory& factory, const Scene& scene, std::uint64_t seed, GameMode mode)
{
    auto game = factory(scene, seed, mode);
    if (!game) throw std::runtime_error("Game factory returned null");
    return game;
}

struct GameHost
{
    GameFactory factory;
    SceneContext context{};
    std::function<void(Game&)> activate{};
};
}  // namespace keke
