@echo off
setlocal
set "TB_PRESET=%~1"
if "%TB_PRESET%"=="" set "TB_PRESET=debug"
if /I "%TB_PRESET%"=="fmt" goto fmt
if /I "%TB_PRESET%"=="check-format" goto checkformat
if /I "%TB_PRESET%"=="test" set "TB_PRESET=debug"
if /I "%TB_PRESET%"=="debug" goto build
if /I "%TB_PRESET%"=="release" goto build
if /I "%TB_PRESET%"=="sanitizer" goto build
if /I "%TB_PRESET%"=="install" goto install
echo Usage: build.bat [debug^|release^|test^|sanitizer^|install^|fmt^|check-format]
echo        set TB_INSTALL_DEBUG=ON to install a Debug build. TB_INSTALL_PREFIX moves the prefix.
exit /b 1
:build
call :use_x64_toolchain
if errorlevel 1 exit /b 1
cmake --preset %TB_PRESET%
if errorlevel 1 exit /b %errorlevel%
cmake --build --preset %TB_PRESET%
if errorlevel 1 exit /b %errorlevel%
ctest --preset %TB_PRESET%
exit /b %errorlevel%
:install
call :use_x64_toolchain
if errorlevel 1 exit /b 1
rem Release, unless TB_INSTALL_DEBUG=ON. The prefix is the user's, unless
rem TB_INSTALL_PREFIX names another. Only the user's prefix joins PATH.
set "TB_PRESET=release"
set "TB_CONFIG=Release"
set "TB_FLAG=OFF"
if /I "%TB_INSTALL_DEBUG%"=="ON" set "TB_PRESET=debug"
if /I "%TB_INSTALL_DEBUG%"=="ON" set "TB_CONFIG=Debug"
if /I "%TB_INSTALL_DEBUG%"=="ON" set "TB_FLAG=ON"
if "%TB_INSTALL_PREFIX%"=="" set "TB_INSTALL_PREFIX=%LOCALAPPDATA%\badger"
cmake --preset %TB_PRESET% -DTB_INSTALL_DEBUG=%TB_FLAG%
if errorlevel 1 exit /b %errorlevel%
cmake --build --preset %TB_PRESET% --target badger --target badger_static --target badger_test --target badger-pack --target badger-icon --target badger_studio
if errorlevel 1 exit /b %errorlevel%
cmake --install build\%TB_PRESET% --config %TB_CONFIG% --prefix "%TB_INSTALL_PREFIX%"
if errorlevel 1 exit /b %errorlevel%
if /I not "%TB_INSTALL_PREFIX%"=="%LOCALAPPDATA%\badger" exit /b 0
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\windows\Add-BadgerPath.ps1" -Bin "%LOCALAPPDATA%\badger\bin"
exit /b %errorlevel%
:use_x64_toolchain
if /I "%VSCMD_ARG_TGT_ARCH%"=="x64" if /I "%VSCMD_ARG_HOST_ARCH%"=="x64" exit /b 0
set "TB_VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%TB_VSWHERE%" (
    echo Visual Studio Installer vswhere.exe was not found. Install Visual Studio with the MSVC C++ build tools. 1>&2
    exit /b 1
)
set "TB_VS_INSTALL="
for /f "usebackq tokens=* delims=" %%i in (`"%TB_VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "TB_VS_INSTALL=%%i"
if not defined TB_VS_INSTALL (
    echo No Visual Studio installation with the MSVC C++ build tools was found. 1>&2
    exit /b 1
)
if not exist "%TB_VS_INSTALL%\Common7\Tools\VsDevCmd.bat" (
    echo Visual Studio developer command script was not found at "%TB_VS_INSTALL%\Common7\Tools\VsDevCmd.bat". 1>&2
    exit /b 1
)
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%TB_VS_INSTALL%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if errorlevel 1 (
    echo Could not initialize the x64 MSVC build environment. 1>&2
    exit /b 1
)
if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
    echo Visual Studio did not initialize an x64 target environment. 1>&2
    exit /b 1
)
exit /b 0
:fmt
cmake -DTB_FORMAT_MODE=write -P cmake/Format.cmake
exit /b %errorlevel%
:checkformat
cmake -DTB_FORMAT_MODE=check -P cmake/Format.cmake
exit /b %errorlevel%
