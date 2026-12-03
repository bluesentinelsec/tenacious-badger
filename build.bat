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
rem Use an x64 Native Tools command prompt so Ninja finds MSVC and ASan DLLs.
cmake --preset %TB_PRESET%
if errorlevel 1 exit /b %errorlevel%
cmake --build --preset %TB_PRESET%
if errorlevel 1 exit /b %errorlevel%
ctest --preset %TB_PRESET%
exit /b %errorlevel%
:install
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
cmake --build --preset %TB_PRESET% --target badger --target badger_static --target badger_studio
if errorlevel 1 exit /b %errorlevel%
cmake --install build\%TB_PRESET% --config %TB_CONFIG% --prefix "%TB_INSTALL_PREFIX%"
if errorlevel 1 exit /b %errorlevel%
if /I not "%TB_INSTALL_PREFIX%"=="%LOCALAPPDATA%\badger" exit /b 0
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\windows\Add-BadgerPath.ps1" -Bin "%LOCALAPPDATA%\badger\bin"
exit /b %errorlevel%
:fmt
cmake -DTB_FORMAT_MODE=write -P cmake/Format.cmake
exit /b %errorlevel%
:checkformat
cmake -DTB_FORMAT_MODE=check -P cmake/Format.cmake
exit /b %errorlevel%
