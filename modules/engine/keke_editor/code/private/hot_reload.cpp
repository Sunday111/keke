#ifdef KEKE_HOT_RELOAD
#include "hot_reload.hpp"

#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/ExecutionEngine/Orc/RTDyldObjectLinkingLayer.h>
#include <llvm/ExecutionEngine/SectionMemoryManager.h>
#include <llvm/Support/TargetSelect.h>

#include <fstream>

#include "reload_platform.hpp"

namespace keke
{
namespace
{
template <class T>
T Checked(llvm::Expected<T> result)
{
    if (!result) throw std::runtime_error(llvm::toString(result.takeError()));
    return std::move(*result);
}

void Check(llvm::Error error)
{
    if (error) throw std::runtime_error(llvm::toString(std::move(error)));
}

bool GameplaySource(const std::filesystem::path& path)
{
    return path.extension() == ".cpp" || path.extension() == ".hpp";
}
}  // namespace

std::filesystem::path GameplayWatcher::SourceRoot(std::string_view slug)
{
    const auto manifest = std::filesystem::path(KEKE_RELOAD_BUILD) / (std::string(slug) + "_editor.sources");
    std::ifstream input(manifest);
    std::string root;
    if (!std::getline(input, root) || root.empty()) throw std::runtime_error("Cannot read " + manifest.string());
    return root;
}

GameplayWatcher::GameplayWatcher(std::filesystem::path root) : root_(std::move(root))
{
    Refresh(true);
}

GameplayWatcher::~GameplayWatcher() = default;

bool GameplayWatcher::Refresh(bool directories_changed)
{
    namespace fs = std::filesystem;
    // Replace the queue on directory moves so paths moved outside the module
    // stop producing events. Subscribe before enumerating each directory.
    if (directories_changed)
    {
        events_ = DirectoryEvents::Create();
        events_->Add(root_);
    }
    decltype(sources_) sources;
    for (const auto& file : fs::recursive_directory_iterator(root_))
    {
        if (file.is_directory())
        {
            if (directories_changed && !file.is_symlink()) events_->Add(file.path());
        }
        else if (GameplaySource(file.path()))
        {
            sources.emplace(file.path(), file.last_write_time());
        }
    }
    sources.swap(sources_);
    return sources != sources_;
}

void GameplayWatcher::Poll(Time now)
{
    auto changes = events_->Poll(GameplaySource);
    rescan_ |= changes.directories;
    if (!changes.files && !rescan_) return;
    try
    {
        const bool changed = Refresh(rescan_);
        rescan_ = false;
        if (!changed && !changes.files) return;
    }
    catch (const std::filesystem::filesystem_error& ex)
    {
        if (ex.code() != std::errc::no_such_file_or_directory || !std::filesystem::exists(root_)) throw;
        // A concurrent save may interrupt installation of watches for the remaining directories.
        rescan_ = true;
    }
    deadline_ = now + std::chrono::milliseconds(500);
}

struct GameplayCode::Linker
{
    std::unique_ptr<llvm::orc::LLJIT> jit;
    bool initialized{};
    ~Linker()
    {
        if (initialized) llvm::logAllUnhandledErrors(jit->deinitialize(jit->getMainJITDylib()), llvm::errs());
    }
};

GameplayCode::GameplayCode(std::string_view slug, std::string_view target) : linker_(std::make_unique<Linker>())
{
    auto object = RunGameplayBuild(slug);
    auto buffer = llvm::MemoryBuffer::getFile(object);
    std::error_code ignored;
    std::filesystem::remove(object, ignored);
    auto image = Checked(llvm::errorOrToExpected(std::move(buffer)));
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmPrinter();
    // RuntimeDyld handles the merged ELF sections emitted by GNU ld -r.
    llvm::orc::LLJITBuilder builder;
    builder.setNumCompileThreads(0);
    builder.setObjectLinkingLayerCreator(
        [](llvm::orc::ExecutionSession& session, auto&...) -> llvm::Expected<std::unique_ptr<llvm::orc::ObjectLayer>>
        {
            return std::make_unique<llvm::orc::RTDyldObjectLinkingLayer>(
                session,
                [](const auto&...) { return std::make_unique<llvm::SectionMemoryManager>(); });
        });
    linker_->jit = Checked(builder.create());
    auto& jit = *linker_->jit;
    Check(jit.addObjectFile(std::move(image)));
    auto symbol =
        target.empty() ? std::string("_ZN4keke10CreateGameERKNS_5SceneEmNS_8GameModeE") : "Make_" + std::string(target);
    auto address = Checked(jit.lookup(symbol));
    Check(jit.initialize(jit.getMainJITDylib()));
    linker_->initialized = true;
    if (target.empty())
    {
        factory = address.toPtr<decltype(factory)>();
    }
    else
    {
        module = address.toPtr<decltype(module)>();
    }
}

GameplayCode::~GameplayCode() = default;
}  // namespace keke
#endif
