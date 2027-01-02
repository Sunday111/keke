#pragma once
#ifdef KEKE_HOT_RELOAD
#include <algorithm>
#include <keke_game/game.hpp>
#include <memory_resource>
namespace keke
{
struct Recording
{
    const Scene scene;
    const std::filesystem::path root;
    const std::uint64_t seed;
    std::pmr::vector<Input> samples;
};

class PlayHistory
{
public:
    static constexpr std::size_t Capacity = 32 * 1024 * 1024 / sizeof(Input);
    explicit PlayHistory(
        std::size_t limit = Capacity,
        std::pmr::memory_resource* storage = std::pmr::get_default_resource())
        : limit_(std::min(limit, Capacity)),
          storage_(storage)
    {
    }

    void Begin(const Scene& scene, const std::filesystem::path& root, std::uint64_t seed) noexcept
    {
        Stop();
        try
        {
            run_ = std::make_shared<Recording>(scene, root, seed, std::pmr::vector<Input>{storage_});
        }
        catch (const std::bad_alloc&)
        {
            reason_ = "Could not record the starting scene";
        }
    }

    void Stop() noexcept
    {
        run_.reset();
        reason_ = {};
    }

    void Record(const Input& input) noexcept
    {
        if (!run_) return;
        auto& samples = run_->samples;
        if (samples.size() == limit_)
        {
            reason_ = "Input history is full";
            run_.reset();
            return;
        }
        try
        {
            if (samples.size() == samples.capacity())
            {
                samples.reserve(std::min(limit_, std::max<std::size_t>(1, 2 * samples.size())));
            }
            samples.push_back(input);
        }
        catch (const std::bad_alloc&)
        {
            reason_ = "Could not store input history";
            run_.reset();
        }
    }

    [[nodiscard]] std::shared_ptr<const std::pmr::vector<Input>> Inputs() const
    {
        if (!run_) return {};
        return {run_, &run_->samples};
    }
    [[nodiscard]] const Recording* Run() const { return run_.get(); }
    [[nodiscard]] std::string_view Unavailable() const { return reason_; }

private:
    std::size_t limit_;
    std::pmr::memory_resource* storage_;
    std::shared_ptr<Recording> run_;
    std::string_view reason_;
};
}  // namespace keke
#endif
