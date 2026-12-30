# Run the harness directly. CTest treats a missing core driver as a skip,
# while the Windows rendering jobs require a triangle read back from WGL and
# from Vulkan.
param([Parameter(Mandatory)][string]$Build)
$ErrorActionPreference = 'Stop'
$version = '26.3.1'
$sha256 = '64e84cf13d67dd354640bf443ed0445e6a83afd06a5729f0750b3744d633b3f1'
$name = "mesa3d-$version-release-msvc.7z"
$archive = Join-Path $env:RUNNER_TEMP $name
$directory = Join-Path $env:RUNNER_TEMP "mesa-$version"
Invoke-WebRequest "https://github.com/pal1000/mesa-dist-win/releases/download/$version/$name" -OutFile $archive
if ((Get-FileHash $archive -Algorithm SHA256).Hash -ne $sha256) { throw 'Mesa archive checksum mismatch' }
& 7z x $archive "-o$directory" -y 'x64/*'
if ($LASTEXITCODE) { throw 'Could not extract the x64 Mesa driver' }

# The engine loads this dispatcher and its siblings from the runner's temporary
# directory. Neither the game export nor the SDK packaging step sees these files.
$env:TB_OPENGL_DRIVER = (Resolve-Path "$directory/x64/opengl32.dll").Path
$env:GALLIUM_DRIVER = 'llvmpipe'
"TB_OPENGL_DRIVER=$env:TB_OPENGL_DRIVER" >> $env:GITHUB_ENV
"GALLIUM_DRIVER=$env:GALLIUM_DRIVER" >> $env:GITHUB_ENV

# Mesa's lavapipe, Vulkan on the CPU, from the same archive: the engine loads
# it in the Vulkan loader's place, as the runner has no Vulkan driver.
$env:TB_VULKAN_DRIVER = (Resolve-Path "$directory/x64/vulkan_lvp.dll").Path
"TB_VULKAN_DRIVER=$env:TB_VULKAN_DRIVER" >> $env:GITHUB_ENV
$vulkan = Join-Path $Build 'bin/tb_tests.exe'
& $vulkan --verbose rhi_draw.a_triangle_covers_the_target_on_vulkan
if ($LASTEXITCODE -eq 77) { throw 'Windows rendering CI requires a Vulkan 1.3 device' }
if ($LASTEXITCODE) { throw "Vulkan triangle readback failed ($LASTEXITCODE)" }

$test = Join-Path $Build 'bin/tb_internal_tests.exe'
& $test --verbose rhi_opengl.offscreen_core_context_draws_and_restores_the_previous_context
if ($LASTEXITCODE -eq 77) { throw 'Windows rendering CI requires an OpenGL 4.1 core driver' }
if ($LASTEXITCODE) { throw "WGL context restoration and triangle readback failed ($LASTEXITCODE)" }
