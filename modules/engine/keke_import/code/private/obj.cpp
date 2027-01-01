#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <keke_import/obj.hpp>
#include <map>
#include <stdexcept>
#include <utility>

namespace keke
{
namespace
{
constexpr std::size_t kMaxBytes = 32 * 1024 * 1024;
constexpr std::size_t kMaxElements = 1 << 20;
constexpr std::size_t kMaxCorners = 128;
constexpr std::string_view kSpace = " \t\r\v\f";

std::string_view Take(std::string_view& remaining, std::string_view separators)
{
    const auto end = remaining.find_first_of(separators);
    auto token = remaining.substr(0, end);
    remaining.remove_prefix(token.size() + (end != std::string_view::npos));
    return token;
}

std::string_view Word(std::string_view& line)
{
    line.remove_prefix(std::min(line.find_first_not_of(kSpace), line.size()));
    return Take(line, kSpace);
}

struct Corner
{
    std::size_t position;
    std::size_t uv = kMaxElements;
    std::size_t normal = kMaxElements;
    auto operator<=>(const Corner&) const = default;
};

class Parser
{
public:
    ObjMesh Parse(std::string_view source)
    {
        if (source.size() > kMaxBytes) Fail("OBJ exceeds 32 MiB");
        while (!source.empty())
        {
            ++line_;
            auto text = Take(source, "\n");
            auto fields = text.substr(0, text.find('#'));
            auto keyword = Word(fields);
            if (keyword.empty()) continue;
            if (keyword == "v")
            {
                Read(positions_, {Real(fields), Real(fields), Real(fields)});
            }
            else if (keyword == "vn")
            {
                const auto n = edt::Vec3f{Real(fields), Real(fields), Real(fields)}.Cast<double>();
                if (n.SquaredLength() <= 0) Fail("zero normal");
                Read(normals_, n.Normalized().Cast<float>());
            }
            else if (keyword == "vt")
            {
                Read(uvs_, {Real(fields), 1.f - Real(fields)});
            }
            else if (keyword == "f")
            {
                Face(fields);
            }
            else if (keyword == "usemtl")
            {
                material_ = Word(fields);
                if (material_.empty()) Fail("missing material name");
            }
            else if (keyword == "mtllib" || keyword == "o" || keyword == "g" || keyword == "s")
            {
                continue;
            }
            else
            {
                Fail("unsupported OBJ directive");
            }
            if (!Word(fields).empty()) Fail("unexpected extra field");
        }
        if (mesh_.indices.empty()) Fail("OBJ contains no faces");
        return std::move(mesh_);
    }

private:
    [[noreturn]] void Fail(std::string_view message) const
    {
        throw ObjDiagnostic{.line = line_, .message = std::string(message)};
    }

    template <class T>
    void Read(std::vector<T>& stream, T value) const
    {
        if (stream.size() >= kMaxElements) Fail("OBJ stream limit exceeded");
        stream.push_back(value);
    }

    template <class T>
    [[nodiscard]] T Number(std::string_view word) const
    {
        if (word.starts_with('+'))
        {
            word.remove_prefix(1);
            if (word.starts_with('-')) Fail("invalid sign");
        }
        if (word.empty()) Fail("missing number");
        T value;
        auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
        if (error != std::errc{} || end != word.data() + word.size()) Fail("invalid number");
        return value;
    }

    float Real(std::string_view& fields) const
    {
        auto value = Number<float>(Word(fields));
        if (!std::isfinite(value)) Fail("non-finite coordinate");
        return value;
    }

    [[nodiscard]] std::size_t Index(std::string_view token, std::size_t count) const
    {
        auto raw = Number<std::int64_t>(token);
        if (!raw || raw < -static_cast<std::int64_t>(count) || std::cmp_greater(raw, count))
        {
            Fail("face index out of range");
        }
        return static_cast<std::size_t>(raw > 0 ? raw - 1 : static_cast<std::int64_t>(count) + raw);
    }

    [[nodiscard]] Corner ParseCorner(std::string_view token) const
    {
        if (token.ends_with('/')) Fail("missing face index");
        Corner c{.position = Index(Take(token, "/"), positions_.size())};
        if (!token.empty())
        {
            auto uv = Take(token, "/");
            if (!uv.empty()) c.uv = Index(uv, uvs_.size());
            if (!token.empty()) c.normal = Index(token, normals_.size());
        }
        return c;
    }

    [[nodiscard]] edt::Vec3f FaceNormal() const
    {
        auto point = [&](std::size_t index)
        {
            return positions_[corners_[index].position].Cast<double>();
        };
        auto a = point(0);
        auto normal = (point(1) - a).Cross(point(2) - a);
        if (normal.SquaredLength() <= 0) Fail("degenerate face");
        normal.Normalize();
        const auto count = corners_.size();
        if (count > 3)
        {
            double scale = 0;
            for (std::size_t i = 1; i < count; ++i) scale = std::max(scale, (point(i) - a).Length());
            for (std::size_t i = 0; i < count; ++i)
            {
                auto origin = point(i);
                if (std::abs(normal.Dot(origin - a)) > scale * 1e-5) Fail("non-planar face, triangulate before import");
                auto next = (i + 1) % count;
                auto inward = normal.Cross(point(next) - origin);
                for (std::size_t j = 0; j < count; ++j)
                {
                    if (j != i && j != next && inward.Dot(point(j) - origin) <= 0)
                    {
                        Fail("face must be strictly convex and simple, triangulate before import");
                    }
                }
            }
        }
        return normal.Cast<float>();
    }

    std::uint32_t Vertex(Corner c, const edt::Vec3f& face_normal)
    {
        bool flat = c.normal == kMaxElements;
        if (flat) c.normal += line_;
        auto [it, inserted] = vertices_.try_emplace(c, static_cast<std::uint32_t>(mesh_.vertices.size()));
        if (inserted)
        {
            auto pos = positions_[c.position];
            if (mesh_.vertices.empty()) mesh_.min_position = mesh_.max_position = pos;
            for (std::size_t i = 0; i < 3; ++i)
            {
                mesh_.min_position[i] = std::min(mesh_.min_position[i], pos[i]);
                mesh_.max_position[i] = std::max(mesh_.max_position[i], pos[i]);
            }
            if (c.uv == kMaxElements && mesh_.warnings.empty())
            {
                mesh_.warnings.push_back({.line = line_, .message = "missing UVs defaulted to zero"});
            }
            Read(
                mesh_.vertices,
                {.position = pos,
                 .normal = flat ? face_normal : normals_[c.normal],
                 .uv = c.uv == kMaxElements ? edt::Vec2f{} : uvs_[c.uv]});
        }
        return it->second;
    }

    void Face(std::string_view& fields)
    {
        corners_.clear();
        for (auto word = Word(fields); !word.empty(); word = Word(fields))
        {
            if (corners_.size() >= kMaxCorners) Fail("face exceeds 128 corners, triangulate before import");
            corners_.push_back(ParseCorner(word));
        }
        if (corners_.size() < 3) Fail("face requires at least three vertices");
        auto count = static_cast<std::uint32_t>(3 * (corners_.size() - 2));
        if (mesh_.indices.size() + count > 3 * kMaxElements) Fail("triangle limit exceeded");
        auto normal = FaceNormal();
        if (mesh_.materials.empty() || mesh_.materials.back().name != material_)
        {
            mesh_.materials.push_back(
                {.name = std::string(material_),
                 .first_index = static_cast<std::uint32_t>(mesh_.indices.size()),
                 .index_count = 0});
        }
        mesh_.materials.back().index_count += count;
        auto first = Vertex(corners_[0], normal);
        auto last = Vertex(corners_[1], normal);
        for (std::size_t i = 2; i < corners_.size(); ++i)
        {
            auto next = Vertex(corners_[i], normal);
            mesh_.indices.insert(mesh_.indices.end(), {first, last, next});
            last = next;
        }
    }

    std::size_t line_ = 0;
    std::string_view material_;
    std::vector<edt::Vec3f> positions_, normals_;
    std::vector<edt::Vec2f> uvs_;
    std::vector<Corner> corners_;
    std::map<Corner, std::uint32_t> vertices_;
    ObjMesh mesh_;
};
}  // namespace

std::expected<ObjMesh, ObjDiagnostic> ParseObj(std::string_view source)
{
    try
    {
        return Parser{}.Parse(source);
    }
    catch (ObjDiagnostic& diagnostic)
    {
        return std::unexpected(std::move(diagnostic));
    }
}

ObjMesh LoadObj(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error(path.string() + ": cannot open OBJ");
    const std::streamoff size = stream.tellg();
    if (size < 0 || std::cmp_greater(size, kMaxBytes))
    {
        throw std::runtime_error(path.string() + ": invalid OBJ size or larger than 32 MiB");
    }
    std::string source(static_cast<std::size_t>(size), '\0');
    if (!stream.seekg(0).read(source.data(), size)) throw std::runtime_error(path.string() + ": cannot read OBJ");
    auto result = ParseObj(source);
    if (!result)
    {
        throw std::runtime_error(
            path.string() + ":" + std::to_string(result.error().line) + ": " + result.error().message);
    }
    return std::move(*result);
}
}  // namespace keke
