# Use the native WGL driver if it meets the raster baseline. Hosted images
# can also carry a standalone Mesa dispatcher in an installed toolchain.
param([Parameter(Mandatory)][string]$Build)
$test = Join-Path $Build 'bin/tb_internal_tests.exe'
$case = 'rhi_opengl.offscreen_core_context_draws_and_restores_the_previous_context'
& $test $case --verbose
if ($LASTEXITCODE -eq 0) { exit 0 }
if ($LASTEXITCODE -ne 77) { throw 'The system WGL rendering test failed' }

$roots = 'C:\msys64', 'C:\mingw64', $env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:ANDROID_HOME
foreach ($root in $roots | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique) {
    foreach ($dll in (Get-ChildItem $root -Recurse -Filter 'opengl32*.dll' -File -ErrorAction SilentlyContinue)) {
        Write-Host "Testing $($dll.FullName)"
        $env:TB_OPENGL_DRIVER = $dll.FullName
        & $test $case --verbose
        if ($LASTEXITCODE -eq 0) {
            "TB_OPENGL_DRIVER=$($dll.FullName)" | Out-File -FilePath $env:GITHUB_ENV -Append -Encoding utf8
            exit 0
        }
    }
}
throw 'The runner has no working OpenGL 4.1 core driver'
