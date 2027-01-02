#include <unistd.h>

#include <cerrno>
#include <filesystem>
#include <iostream>
#include <keke_scene/scene.hpp>
#include <nlohmann/json.hpp>
#include <system_error>
#include <vector>

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    try
    {
        if (argc < 3 || std::string_view(argv[1]) != "--game")
        {
            throw std::invalid_argument("Usage: keke_launcher --game game.keke.json [arguments]");
        }
        const auto manifest = fs::absolute(argv[2]);
        const auto project = keke::ReadJsonFile(manifest);
        const auto game = project.at("game").get<std::string>();
        constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
        if (project.at("version") != 2 || game.empty() || !letters.contains(game.front()) ||
            game.find_first_not_of(std::string(letters) + "0123456789") != std::string::npos)
        {
            throw std::invalid_argument("Expected a version 2 project with a valid game target");
        }
        const auto target = game + "_player";
        auto executable = (fs::read_symlink("/proc/self/exe").parent_path() / target).string();
        auto path = manifest.string();
        std::string option = "--manifest";
        std::vector<char*> args{executable.data(), option.data(), path.data()};
        for (int i = 3; i < argc; ++i) args.push_back(argv[i]);
        args.push_back(nullptr);
        execv(executable.c_str(), args.data());
        const int error = errno;
        throw std::system_error(error, std::generic_category(), "Cannot launch " + executable + ". Build " + target);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
