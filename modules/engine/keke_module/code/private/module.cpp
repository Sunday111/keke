#include <keke_module/module.hpp>
#include <unordered_set>

namespace keke
{
Engine::Engine(const std::vector<ModuleFactory>& residents, const ModuleFactory& gameplay)
{
    try
    {
        modules_.reserve(residents.size() + (gameplay ? 1U : 0U));
        std::unordered_set<TypeId> ids;
        const auto construct = [&](const ModuleFactory& factory)
        {
            if (!factory) throw std::invalid_argument("Missing module factory");
            auto& instance = modules_.emplace_back(factory());
            if (!instance) throw std::invalid_argument("Null module");
            const auto id = instance->GetTypeId();
            if (id == TypeId{} || !ids.insert(id).second)
            {
                throw std::invalid_argument("Empty or duplicate module GUID");
            }
        };
        for (const auto& factory : residents) construct(factory);
        if (gameplay) construct(gameplay);
        for (std::size_t i = 0; i < residents.size(); ++i)
        {
            schema_offsets_.push_back(registration_.Count());
            ModuleRegistration registration(services_, registration_, i);
            modules_[i]->Register(registration);
        }
        scenes_ = registration_.Finish();
        for (auto& instance : modules_)
        {
            ModuleContext context(services_, scenes_, started_);
            instance->Start(context);
            ++started_;
        }
    }
    catch (...)
    {
        Shutdown();
        throw;
    }
}

Engine::~Engine()
{
    Shutdown();
}

void Engine::Shutdown() noexcept
{
    while (started_) modules_[--started_]->Stop();
    while (!modules_.empty())
    {
        if (modules_.size() == schema_offsets_.size())
        {
            const auto owner = modules_.size() - 1;
            std::erase_if(services_, [owner](const auto& item) { return item.second.owner == owner; });
            registration_.RemoveSince(schema_offsets_.back());
            schema_offsets_.pop_back();
        }
        modules_.pop_back();
    }
    scenes_.reset();
}
}  // namespace keke
