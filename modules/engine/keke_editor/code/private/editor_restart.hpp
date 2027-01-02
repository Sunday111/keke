#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace keke
{
struct Restart
{
    std::filesystem::path scene;
    std::filesystem::path manifest;
    std::string selection;
    std::uint64_t seed{};

    [[nodiscard]] std::vector<std::string> Arguments(const char* executable) const
    {
        // Re-read saved graphics settings instead of repeating temporary overrides.
        std::vector<std::string> args{executable, "--project", scene.string(), "--seed", std::to_string(seed)};
        if (!manifest.empty()) args.insert(args.end(), {"--manifest", manifest.string()});
        // Keep IDs beginning with -- distinct from command-line options.
        args.insert(args.end(), {"--restore-selection", "id:" + selection});
        return args;
    }
};
}  // namespace keke
