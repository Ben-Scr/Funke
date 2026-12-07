#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <cstdlib>
#include <iostream>
extern bool InitializeLoadingResourceBackend();
extern void ShutdownLoadingResourceBackend();

// The compiled SceneManager/scene loader call Bolt struct registration, which the engine DLL does not export and
// which plays no part in the loading cases.
namespace Funke::BoltScriptHost { void RegisterNativeStructs() {} }
int main(int argc, char** argv) {
    const bool gpu = std::getenv("FUNKE_LOADING_GPU_TEST") != nullptr;
    if (gpu && !InitializeLoadingResourceBackend()) return 77;
    doctest::Context context(argc, argv);
    if (!gpu) context.addFilter("test-case-exclude", "Large texture publication*,Font family selects*,Texture partial transfers*");
    const int result = context.run();
    if (gpu) ShutdownLoadingResourceBackend();
    return result;
}
