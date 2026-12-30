/* Linked into each of the project's Windows executables, never the engine
 * library: hybrid-graphics drivers read these exports from the process image
 * when the first graphics API loads them.
 *
 * Direct3D chooses its adapter through DXGI, but WGL has no adapter
 * selection. Without these exports, NVIDIA Optimus and AMD switchable
 * graphics run OpenGL on the integrated GPU that drives the laptop's panel.
 * The names and values are the vendors' documented contract, which is why
 * they carry no tb_ prefix. Unreal exports the same pair from its launcher. */
#include <stdint.h>

#if defined(__cplusplus)
extern "C"
{
#endif

    /** NVIDIA Optimus: 1 runs the process's graphics on the discrete GPU. */
    __declspec(dllexport) extern const uint32_t NvOptimusEnablement;
    __declspec(dllexport) const uint32_t NvOptimusEnablement = 1;

    /** AMD PowerXpress: 1 asks for the high-performance GPU. */
    __declspec(dllexport) extern const uint32_t AmdPowerXpressRequestHighPerformance;
    __declspec(dllexport) const uint32_t AmdPowerXpressRequestHighPerformance = 1;

#if defined(__cplusplus)
}
#endif
