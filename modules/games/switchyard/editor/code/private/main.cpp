#include <keke_app/host.hpp>
int main(int argc, char** argv)
{
    return keke::RunEditor(argc, argv, "keke_switchyard_example", KEKE_PROJECT_MANIFEST, {.factory = keke::CreateGame});
}
