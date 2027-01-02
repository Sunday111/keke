#include <keke_cli/cli.hpp>

#include "keke_project.hpp"
int main(int argc, char** argv)
{
    return keke::RunProject(
        argc,
        argv,
        keke::Project,
        [&](keke::Engine& engine)
        { return keke::RunCli(argc, argv, "keke_lantern_vault_example", engine.Host(), keke::ProjectScene); });
}
