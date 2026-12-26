// The deferred lighting of a frame that has no shadow map, without the
// code that reads one: it is most of the shader, and a slow or a software
// GPU pays for it whether or not it runs.
#define LIGHTING_UNSHADOWED 1
#include "DeferredLighting.hlsl"
