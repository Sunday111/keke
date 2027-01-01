#include <keke_app/host.hpp>
int main(int argc, char** argv)
{
    return keke::RunPlayer(argc, argv, "keke_twinforge_example", {.factory = keke::CreateGame});
}
