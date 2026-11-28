# Use the native WGL driver if it meets the raster baseline. Hosted images
# can also carry a standalone Mesa dispatcher in an installed toolchain.
param([Parameter(Mandatory)][string]$Build)
$test = Join-Path $Build 'bin/tb_internal_tests.exe'
$case = 'rhi_opengl.offscreen_core_context_draws_and_restores_the_previous_context'
& $test $case --verbose
if ($LASTEXITCODE -eq 0) { exit 0 }
if ($LASTEXITCODE -ne 77) { throw 'The system WGL rendering test failed' }

# Report installed dispatchers outside Windows itself so a runner image with
# a standalone software driver can be identified without loading unknown DLLs.
$installed = & where.exe /r C:\ 'opengl32*.dll' 2>$null
$installed | Where-Object { $_ -notlike "$env:SystemRoot\*" } | ForEach-Object { Write-Host $_ }
throw 'The runner has no system OpenGL 4.1 core driver'
