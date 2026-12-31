#include <keke_app/host.hpp>
#include <keke_lantern_vault_example/light_paths.hpp>
int main(int argc, char** argv)
{
    return keke::RunEditor(argc, argv, "keke_lantern_vault_example", lantern_vault::RegisterPanels);
}
