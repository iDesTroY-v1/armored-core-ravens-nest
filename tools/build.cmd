@echo off
rem Configure and build with clang-cl inside a Visual Studio 2022 x64 developer environment.
rem Usage: tools\build.cmd [debug|release|dev|watch]
rem Needs Visual Studio 2022 or its Build Tools with "Desktop development with C++" and
rem "C++ Clang tools for Windows" (see README). SDL3 and Dear ImGui are downloaded by the build.
setlocal
set CONFIG=%1
if "%CONFIG%"=="" set CONFIG=debug
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
set VSDIR=
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Llvm.Clang -property installationPath`) do set VSDIR=%%i
if "%VSDIR%"=="" (
  echo Visual Studio 2022 with "C++ Clang tools for Windows" was not found. See README, Setup.
  exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if not defined VCINSTALLDIR (
  echo Visual Studio could not be set up for building.
  exit /b 1
)
rem Use Visual Studio's own cmake and ninja: others on the PATH (devkitPro's) cannot build this.
set "PATH=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cd /d "%~dp0.."
set PRESET=clang-cl
if /i "%CONFIG%"=="watch" set PRESET=clang-cl-watch
if /i "%CONFIG%"=="dev" set PRESET=clang-cl-dev
rem A build folder made with the vcpkg setup of before is set up afresh.
if exist "build\%PRESET%\CMakeCache.txt" findstr /c:"vcpkg.cmake" "build\%PRESET%\CMakeCache.txt" >nul && del "build\%PRESET%\CMakeCache.txt"
cmake --preset %PRESET%
if errorlevel 1 exit /b 1
cmake --build --preset %CONFIG%
if errorlevel 1 exit /b 1
rem The release build also puts the player's program in the play folder (tools\tidy.ps1), or here.
if /i not "%CONFIG%"=="release" exit /b 0
set "PLAY=."
if exist "..\Armored Core Gen 1 Trilogy\game\" set "PLAY=..\Armored Core Gen 1 Trilogy"
copy /y "build\clang-cl\Release\Armored Core Gen 1 Trilogy.exe" "%PLAY%\" >nul
if errorlevel 1 (
  echo Could not replace the exe. Close the game, then run this again.
  exit /b 1
)
echo built> "build\new-exe.txt"
echo Built "Armored Core Gen 1 Trilogy.exe" in "%PLAY%"
