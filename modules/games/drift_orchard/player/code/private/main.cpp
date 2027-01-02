#include <keke_app/host.hpp>

#include "keke_project.hpp"
int main(int argc, char** argv)
{
    return keke::RunProject(
        argc,
        argv,
        keke::Project,
        [&](keke::Engine& engine) { return keke::RunPlayer(argc, argv, "keke_drift_orchard_example", engine.Host()); });
}
