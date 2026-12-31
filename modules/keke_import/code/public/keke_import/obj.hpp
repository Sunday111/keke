#pragma once

#include <cstddef>
#include <cstdint>
#include <edt/math/matrix.hpp>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace keke
{
struct ObjVertex
{
    edt::Vec3f position;
    edt::Vec3f normal;
    edt::Vec2f uv;
};

struct ObjMaterialRange
{
    std::string name;
    std::uint32_t first_index;
    std::uint32_t index_count;
};

struct ObjDiagnostic
{
    std::size_t line;
    std::string message;
};

struct ObjMesh
{
    std::vector<ObjVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<ObjMaterialRange> materials;
    edt::Vec3f min_position{};
    edt::Vec3f max_position{};
    std::vector<ObjDiagnostic> warnings;
};

[[nodiscard]] std::expected<ObjMesh, ObjDiagnostic> ParseObj(std::string_view source);
[[nodiscard]] ObjMesh LoadObj(const std::filesystem::path& path);
}  // namespace keke
