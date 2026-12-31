#include <keke_desktop/host.hpp>
#include <lantern_vault/light_paths.hpp>
int main(int argc, char** argv)
{
    return keke::RunEditor(argc, argv, "lantern_vault", lantern_vault::RegisterPanels);
}
