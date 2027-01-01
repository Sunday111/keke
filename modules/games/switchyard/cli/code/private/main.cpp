#include <keke_cli/cli.hpp>
int main(int argc, char** argv)
{
    return keke::RunCli(argc, argv, "keke_switchyard_example", {.factory = keke::CreateGame});
}
