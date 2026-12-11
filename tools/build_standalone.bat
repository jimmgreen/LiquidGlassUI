@echo off
rem 按目标增量构建到 build-standalone（-k 0 一次列出全部错误）；正式构建用根目录 build.bat。
rem 用法：tools\build_standalone.bat [目标...]（默认全部）
setlocal
set "VSLANG=1033"
set "ROOT=%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
    echo error: Visual Studio C++ toolset not found.
    exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cmake -S "%ROOT%" -B "%ROOT%\build-standalone" -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
if "%~1"=="" (cmake --build "%ROOT%\build-standalone" -- -k 0) else (cmake --build "%ROOT%\build-standalone" --target %* -- -k 0)
