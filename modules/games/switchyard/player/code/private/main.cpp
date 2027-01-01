#include <keke_app/host.hpp>
int main(int argc, char** argv)
{
    return keke::RunPlayer(argc, argv, "keke_switchyard_example", {.factory = keke::CreateGame});
}
