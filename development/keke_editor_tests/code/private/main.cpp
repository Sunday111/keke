#include <chrono>
#include <fstream>
#include <iostream>
#include <keke_editor/editor.hpp>
#include <keke_scene/scene.hpp>
#include <keke_scene/schema.hpp>
#include <kiki/ui.hpp>
#include <stdexcept>

namespace
{
using namespace keke;
namespace fs = std::filesystem;

void Check(bool condition, std::string_view error)
{
    if (!condition) throw std::runtime_error(std::string(error));
}

struct Fixture
{
    fs::path root = fs::temp_directory_path() /
                    ("keke-editor-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path file = root / "scene.json";
    Fixture()
    {
        Check(fs::create_directory(root), "Could not create fixture directory");
        Scene scene;
        scene.name = "Workshop";
        Object room;
        room.id = "room";
        room.name = "Room";
        room.position = {2, 1, 0};
        Object lamp;
        lamp.id = "lamp";
        lamp.name = "Lamp";
        lamp.parent = room.id;
        lamp.position = {1, 0, 0};
        scene.objects = {room, lamp};
        SaveScene(file, scene);
        scene.name = "Gallery";
        SaveScene(root / "gallery.json", scene);
        std::ofstream(root / "lamp.ppm") << "P6\n1 1\n255\nRGB";
    }
    ~Fixture()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

struct Driver
{
    Fixture fixture;
    Editor editor{fixture.file};
    kiki::Context ui;
    Frame frame;
    V2 size{1280, 720};
    const kiki::DrawList* draws{};

    Action Draw(bool playing = false, bool paused = false)
    {
        ui.BeginFrame(size, 1 / 60.f);
        auto action = editor.Draw(ui, size, playing, paused, {}, &frame);
        draws = &ui.EndFrame();
        return action;
    }
    V2 At(std::string_view name) const
    {
        for (auto& item : *draws)
            if (item.text == name) return item.bounds.position + V2{3, 3};
        throw std::runtime_error("Missing control " + std::string(name));
    }
    Action Click(std::string_view name, bool playing = false, bool paused = false)
    {
        Draw(playing, paused);
        ui.Move(At(name));
        ui.Mouse(kiki::ButtonId::Left, true);
        Draw(playing, paused);
        ui.Mouse(kiki::ButtonId::Left, false);
        return Draw(playing, paused);
    }
    void Drag(V2 start, V2 end, bool cancel = false)
    {
        ui.Move(start);
        ui.Mouse(kiki::ButtonId::Left, true);
        Draw();
        ui.Move((start + end) * .5f);
        Draw();
        ui.Move(end);
        Draw();
        if (cancel) ui.Keyboard(kiki::Key::Escape, true);
        ui.Mouse(kiki::ButtonId::Left, false);
        Draw();
        if (cancel) ui.Keyboard(kiki::Key::Escape, false);
        Draw();
    }
};

struct LampSettings
{
    bool lit = true;
};

void Test()
{
    RegisterComponentSchema(ComponentSchema<LampSettings>("LampSettings").Field<&LampSettings::lit>("lit", "Lit"));
    Driver d;
    auto& editor = d.editor;
    auto revision = Revision(editor.Draft());
    auto version = editor.Version();
    d.Draw();
    Check(!editor.IsDirty() && editor.Version() == version, "Idle updates changed scene");
    Check(std::abs(editor.extent.x() / editor.extent.y() - 16.f / 9) < .0001f, "Sprite viewport aspect");
    d.Drag(d.At("lamp.ppm"), editor.origin + editor.extent * .5f);
    auto& placed = editor.Draft().objects.back();
    Check(
        placed.visual && placed.visual->asset == "lamp.ppm" && placed.position.SquaredLength() < .0001f,
        "Drop texture at viewport centre");
    Frame preview;
    editor.AppendDraftVisuals(preview);
    Check(
        preview.sprites.size() == 1 && (preview.sprites.front().center - V2{640, 360}).Length() < 1.f,
        "Dropped sprite preview");
    d.Click("Undo");
    Check(editor.Draft().objects.size() == 2 && !editor.IsDirty(), "Undo texture drop");
    Frame restored;
    editor.AppendDraftVisuals(restored);
    Check(restored.sprites.empty(), "Undo retained a stale sprite");
    d.Click("+ Sprite");
    Check(editor.Draft().objects.front().visual.has_value(), "Add sprite");
    d.Click("Undo");
    Check(!editor.Draft().objects.front().visual, "Undo visual");
    d.Click("Local rotation and scale");
    d.Draw();
    const auto start = d.At("Rotate Y (rad)");
    d.ui.Move(start);
    d.ui.Mouse(kiki::ButtonId::Left, true);
    d.Draw();
    d.ui.Move(start + V2{170, 0});
    d.Draw();
    const auto turned = editor.Draft().objects.front().LocalFrame().x;
    d.Draw();
    Check(
        turned.x() < 0 && (editor.Draft().objects.front().LocalFrame().x - turned).Length() < 1.e-5f,
        "Pitch jumped while dragging");
    d.ui.Keyboard(kiki::Key::Escape, true);
    d.Draw();
    d.ui.Mouse(kiki::ButtonId::Left, false);
    d.ui.Keyboard(kiki::Key::Escape, false);
    d.Draw();
    Check(!editor.IsDirty() && Revision(editor.Draft()) == revision, "Cancel rotation");
    d.Click("Local rotation and scale");
    d.Click("Add component");
    d.Click("LampSettings");
    Check(editor.Draft().objects.front().components.contains("LampSettings"), "Attach registered component");
    d.Click("Lit");
    Check(
        !ComponentFields(editor.Draft().objects.front()).at("LampSettings").at("lit").get<bool>(),
        "Typed field edit");
    d.Click("Undo");
    d.Click("Undo");
    Check(!editor.IsDirty(), "Undo component edits");
    d.Draw();
    auto speed = d.At("Speed");
    d.Drag(speed, speed + V2{40, 0});
    Check(
        editor.IsDirty() && editor.Draft().objects.front().speed > 2.99f && editor.Version() > version,
        "Missing draft edit");
    Check(Revision(LoadScene(d.fixture.file)) == revision, "Inspector modified disk");
    Check(d.Click("Play") == Action::Play, "Play");
    Check(d.Click("Pause", true) == Action::Pause, "Pause");
    Check(d.Click("Step", true, true) == Action::Step, "Step");
    Check(d.Click("Resume", true, true) == Action::Pause, "Resume");
    Check(d.Click("Stop", true) == Action::Stop, "Stop");
    Check(d.Click("Run player") == Action::RunPlayer, "Run player");
    d.Click("Undo");
    Check(!editor.IsDirty() && revision == Revision(editor.Draft()), "Drag must form one undo step across Play");
    d.Click("Redo");
    d.Click("Save");
    Check(!editor.IsDirty() && LoadScene(d.fixture.file).objects.front().speed > 2.99f, "Save draft");
    d.Drag(d.At("Lamp"), d.At("Workshop"));
    Check(
        editor.Draft().objects.at(1).parent.empty() && editor.Draft().objects.at(1).position.x() > 2.99f,
        "Keep world on reparent");
    d.Click("Undo");
    Check(!editor.IsDirty() && editor.Draft().objects.at(1).parent == "room", "Undo parent");
    V2 lamp = editor.origin + editor.extent * V2{11.f / 16, 3.5f / 9};
    d.Drag(lamp, lamp + V2{50, 0}, true);
    Check(!editor.IsDirty(), "Escape must cancel viewport drag");
    d.Drag(lamp, lamp + V2{50, 0});
    Check(editor.IsDirty() && editor.Draft().objects.at(1).position.x() > 1.1f, "Viewport picking and drag");
    d.Click("Undo");
    d.Click("+ Root");
    Check(editor.Draft().objects.size() == 3, "Add root");
    d.Click("Close");
    Check(d.ui.HasModal(), "Unsaved close prompt");
    d.Click("Cancel");
    Check(!d.ui.HasModal() && editor.IsDirty(), "Cancelling close lost edits");
    auto changed = LoadScene(d.fixture.file);
    changed.name = "External";
    SaveScene(d.fixture.file, changed);
    d.Click("Save");
    Check(editor.IsDirty() && LoadScene(d.fixture.file).name == "External", "Stale draft overwrote external change");
    d.Click("Reload");
    Check(d.ui.HasModal(), "Reload prompt");
    d.ui.Keyboard(kiki::Key::Escape, true);
    d.Draw();
    d.ui.Keyboard(kiki::Key::Escape, false);
    d.Draw();
    d.Click("gallery.json");
    d.Click("Open scene");
    Check(d.ui.HasModal(), "Switching scene must prompt for unsaved changes");
    d.Click("Discard");
    Check(!editor.IsDirty() && editor.Draft().name == "Gallery", "Open alternate scene");
    auto width = editor.extent.x();
    d.Drag(d.At("Inspector"), d.At("Hierarchy"));
    Check(editor.extent.x() > width, "Dock layout did not collapse empty region");
}

void TestPrefabInspector()
{
    Driver d;
    d.size = {1600, 1400};
    std::ofstream(d.fixture.file) << R"({
        "name":"Workshop","objects":[],
        "prefabs":{"lamp":{"objects":[{"id":"lens","name":"Lens","properties":{"power":2}}]}},
        "instances":[{"id":"left","prefab":"lamp","overrides":{"lens":{
            "properties":{"base":{"power":2},"value":{"power":4}},"speed":{"base":2,"value":5}
        }}},{"id":"right","prefab":"lamp"}]
    })";
    d.Click("Reload");
    d.editor.Select("left/lens");
    d.Click("Local overrides");
    auto& scene = d.editor.Draft();
    d.Click("Name");
    auto press = [&](kiki::Key key)
    {
        d.ui.Keyboard(key, true);
        d.Draw();
        d.ui.Keyboard(key, false);
        d.Draw();
    };
    d.ui.Keyboard(kiki::Key::LeftCtrl, true);
    press(kiki::Key::A);
    d.ui.Keyboard(kiki::Key::LeftCtrl, false);
    press(kiki::Key::Backspace);
    press(kiki::Key::Enter);
    Check(scene.objects.at(0).name == "Lens" && !d.editor.IsDirty(), "Invalid name escaped rollback");
    d.At("Each scene object needs an id and name");
    d.Click("Apply");
    Check(std::abs(scene.objects.at(1).properties.at("power") - 4) < .001f, "Apply one property to sibling");
    Check(OverrideFields(scene, "left/lens") == std::vector<std::string>{"speed"}, "Keep other fields local");
    d.Click("Undo");
    Check(!d.editor.IsDirty(), "Undo field promotion");
    d.Click("Revert");
    Check(std::abs(scene.objects.at(0).properties.at("power") - 2) < .001f, "Revert one property");
    d.Click("Undo");
    Check(!d.editor.IsDirty() && OverrideFields(scene, "left/lens").size() == 2, "Undo field revert");
}
}  // namespace
int main()
{
    try
    {
        Test();
        TestPrefabInspector();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
