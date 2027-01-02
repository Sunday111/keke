#include "keke_project.hpp"

int main(int argc, char** argv)
{
    return keke::RunEditorProject(
        argc,
        argv,
        "keke_switchyard_example",
        KEKE_PROJECT_MANIFEST,
        keke::GameplayTarget,
        keke::Project);
}
