# Run the harness directly. CTest treats a missing core driver as a skip,
# while the Windows rendering jobs require a triangle read back from WGL.
param([Parameter(Mandatory)][string]$Build)
$test = Join-Path $Build 'bin/tb_internal_tests.exe'
& $test --verbose rhi_opengl.offscreen_core_context_draws_and_restores_the_previous_context
if ($LASTEXITCODE -eq 77) { throw 'Windows rendering CI requires an OpenGL 4.1 core driver' }
if ($LASTEXITCODE) { throw "WGL context restoration and triangle readback failed ($LASTEXITCODE)" }
