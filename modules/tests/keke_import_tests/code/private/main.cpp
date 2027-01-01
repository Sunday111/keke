#include <iostream>
#include <keke_import/obj.hpp>
#include <stdexcept>

namespace
{
constexpr std::string_view kSquare = "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n";
void Check(bool ok, std::string_view message)
{
    if (!ok) throw std::runtime_error(std::string(message));
}

void TestFace()
{
    auto result = keke::ParseObj(std::string(kSquare) + "\t f  -4\t-3 -2 -1 # quad\r\n");
    Check(result.has_value(), "quad rejected");
    auto& mesh = *result;
    Check(mesh.vertices.size() == 4 && mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3}, "quad winding");
    Check(mesh.min_position == edt::Vec3f{0, 0, 0} && mesh.max_position == edt::Vec3f{1, 1, 0}, "bounds");
    Check(mesh.warnings.size() == 1 && mesh.warnings[0].line == 5, "missing uv warning");
    for (auto& v : mesh.vertices)
    {
        Check(v.normal == edt::Vec3f{0, 0, 1}, "flat normal");
        Check(v.uv == edt::Vec2f{0, 0}, "default uv");
    }
    auto reverse = keke::ParseObj(std::string(kSquare) + "f 1 4 3 2");
    Check(reverse && reverse->vertices[0].normal == edt::Vec3f{0, 0, -1}, "clockwise unit normal");
}

void TestSeams()
{
    auto result = keke::ParseObj(std::string(kSquare) + R"(vn 0 0 2
vt +0.25 0.75
vt 1 1
usemtl rust
f 1/1/1 2/1/1 3/1/1
usemtl glass
f -4/-1/-1 -2/-2/-1 -1/-2/-1
)");
    Check(result.has_value(), "tuple indices rejected");
    auto& mesh = *result;
    Check(mesh.warnings.empty() && mesh.vertices.size() == 5, "UV seam deduplication");
    Check(mesh.vertices[0].uv == edt::Vec2f{0.25f, 0.25f}, "upper left UV origin");
    Check(mesh.vertices[0].normal == edt::Vec3f{0, 0, 1}, "normalise supplied normal");
    Check(mesh.indices[2] == mesh.indices[4] && mesh.indices[0] != mesh.indices[3], "tuple identity");
    Check(
        mesh.materials.size() == 2 && mesh.materials[0].name == "rust" && mesh.materials[1].name == "glass" &&
            mesh.materials[1].first_index == 3 && mesh.materials[1].index_count == 3,
        "material ranges");
    auto sharp = keke::ParseObj(std::string(kSquare) + "vn 0 0 1\nf 1//1 2//1 3//1\nf 1 3 4");
    Check(sharp && sharp->vertices.size() == 6, "generated and supplied normals remain separate");
    auto uv = keke::ParseObj(std::string(kSquare) + "vt 0 1\nf 1/1 2/1 3/1");
    Check(uv && uv->vertices[0].normal == edt::Vec3f{0, 0, 1}, "UV-only tuple");
}

void TestInvalid()
{
    for (auto bad :
         {"f 1 2",
          "f 1 2 0",
          "f 1 2 -5",
          "f 1 2 5",
          "f 1 2 2",
          "f 1 2 4 3",
          "f 1/ 2 3",
          "f 1// 2 3",
          "f 1///1 2 3",
          "f 1/1 2 3",
          "f 1//-1 2 3",
          "f 1 2 9999999999999999999999",
          "v 1 2 inf",
          "v nan 0 0",
          "v +-1 2 3",
          "vn 0 0 0",
          "l 1 2"})
    {
        auto result = keke::ParseObj(std::string(kSquare) + bad);
        Check(!result && result.error().line == 5 && !result.error().message.empty(), bad);
    }
    auto nonplanar = keke::ParseObj(std::string(kSquare) + "v 0 1 1\nf 1 2 3 5");
    Check(!nonplanar && nonplanar.error().line == 6, "nonplanar");
    auto concave = keke::ParseObj(std::string(kSquare) + "v 0.5 0.1 0\nf 1 2 3 5 4");
    Check(!concave && concave.error().line == 6, "concave");
    std::string huge = std::string(kSquare) + "f";
    for (int i = 0; i < 129; ++i) huge += " 1";
    auto capped = keke::ParseObj(huge);
    Check(!capped && capped.error().message.contains("128"), "face cap");
}
}  // namespace

int main()
{
    try
    {
        TestFace();
        TestSeams();
        TestInvalid();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
