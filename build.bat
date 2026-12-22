@echo off
rem ===========================================================================
rem  build.bat - builds the double pendulum simulator, the PPO trainer and
rem              their checks
rem
rem    build.bat          use g++ (MinGW-w64) if it is on PATH, else Visual Studio
rem    build.bat gcc      use g++
rem    build.bat msvc     use Visual Studio (cl.exe), found automatically
rem    build.bat test     also run the checks after building: the physics, the
rem                       PPO agent and the simulator program itself
rem    build.bat strict   treat compiler warnings as errors (as the GitHub checks do)
rem                       (combine freely, e.g.  build.bat msvc strict test)
rem
rem  Output: DoublePendulum.exe (the simulator), ppo_train.exe (trains the
rem          agent), physics_tests.exe, rl_tests.exe and app_tests.exe (the checks).
rem  smoke_test.ps1 then starts the simulator, closes it and checks it ran.
rem ===========================================================================
setlocal EnableExtensions
cd /d "%~dp0"

set "COMPILER="
set "RUNTESTS="
set "STRICT="
if "%~1"=="/?" goto :usage
for %%A in (%*) do (
    if /i "%%~A"=="gcc"  set "COMPILER=gcc"
    if /i "%%~A"=="g++"  set "COMPILER=gcc"
    if /i "%%~A"=="msvc" set "COMPILER=msvc"
    if /i "%%~A"=="test" set "RUNTESTS=1"
    if /i "%%~A"=="strict" set "STRICT=1"
    if /i "%%~A"=="help" goto :usage
)
if not defined COMPILER (
    where g++ >nul 2>nul && (set "COMPILER=gcc") || (set "COMPILER=msvc")
)
if "%COMPILER%"=="gcc" goto :gcc
goto :msvc

rem ---- MinGW-w64 g++ ---------------------------------------------------------
:gcc
where g++ >nul 2>nul || goto :nocompiler
set "FLAGS=-std=c++17 -O2 -Wall -Wextra"
set "TARGET="
for /f "delims=" %%M in ('g++ -dumpmachine') do set "TARGET=%%M"
rem 32-bit x86 compilers default to x87 maths, whose extra precision makes
rem results depend on the optimiser; SSE2 gives plain IEEE double arithmetic,
rem exactly as on 64-bit builds.
echo %TARGET%| findstr /b /i "i386 i486 i586 i686" >nul && set "FLAGS=%FLAGS% -msse2 -mfpmath=sse"
if defined STRICT set "FLAGS=%FLAGS% -Wpedantic -Wshadow -Werror"
echo Compiler: g++ (%TARGET%)
echo   DoublePendulum.exe
g++ %FLAGS% -mwindows -static pendulum_sim.cpp -o DoublePendulum.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs || goto :failed
echo   ppo_train.exe
g++ %FLAGS% -static ppo_train.cpp -o ppo_train.exe || goto :failed
echo   physics_tests.exe
g++ %FLAGS% -static physics_tests.cpp -o physics_tests.exe || goto :failed
echo   rl_tests.exe
g++ %FLAGS% -static rl_tests.cpp -o rl_tests.exe || goto :failed
echo   app_tests.exe
g++ %FLAGS% -static app_tests.cpp -o app_tests.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs || goto :failed
goto :built

rem ---- Visual Studio (MSVC) --------------------------------------------------
:msvc
where cl >nul 2>nul && goto :msvc_ready
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :nocompiler
set "VSDIR="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%I"
if not defined VSDIR goto :nocompiler
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" goto :nocompiler
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
where cl >nul 2>nul || goto :nocompiler
:msvc_ready
set "FLAGS=/nologo /std:c++17 /O2 /EHsc /W4 /permissive- /utf-8"
if defined STRICT set "FLAGS=%FLAGS% /WX"
echo Compiler: Visual Studio (cl.exe)
echo   DoublePendulum.exe
cl %FLAGS% pendulum_sim.cpp /Fe:DoublePendulum.exe /link /SUBSYSTEM:WINDOWS >build.log || (type build.log & goto :failed)
echo   ppo_train.exe
cl %FLAGS% ppo_train.cpp /Fe:ppo_train.exe >build.log || (type build.log & goto :failed)
echo   physics_tests.exe
cl %FLAGS% physics_tests.cpp /Fe:physics_tests.exe >build.log || (type build.log & goto :failed)
echo   rl_tests.exe
cl %FLAGS% rl_tests.cpp /Fe:rl_tests.exe >build.log || (type build.log & goto :failed)
echo   app_tests.exe
cl %FLAGS% app_tests.cpp /Fe:app_tests.exe >build.log || (type build.log & goto :failed)
del /q pendulum_sim.obj ppo_train.obj physics_tests.obj rl_tests.obj app_tests.obj build.log 2>nul
goto :built

rem ---- Results ----------------------------------------------------------------
:built
echo Built DoublePendulum.exe, ppo_train.exe, physics_tests.exe, rl_tests.exe and app_tests.exe
if defined RUNTESTS (
    echo.
    .\physics_tests.exe || goto :failed
    echo.
    .\rl_tests.exe || goto :failed
    echo.
    .\app_tests.exe || goto :failed
)
echo.
echo Start DoublePendulum.exe to run the simulator; press A there for the PPO agent.
echo Train a new agent with ppo_train.exe (ppo_train help lists the options).
set "RESULT=0"
goto :finish

:nocompiler
echo No C++ compiler was found. Install either of these, then run build.bat again:
echo   - MinGW-w64 g++ (for example from https://winlibs.com), with its bin folder on PATH
echo   - Visual Studio 2019 or later, or its Build Tools, with "Desktop development with C++"
set "RESULT=1"
goto :finish

:failed
echo.
echo Build failed.
set "RESULT=1"
goto :finish

:usage
echo Usage: build.bat [gcc ^| msvc] [strict] [test]
echo   gcc    build with g++ (MinGW-w64)
echo   msvc   build with Visual Studio's cl.exe
echo   strict treat compiler warnings as errors
echo   test   run the checks after building: physics, PPO agent, simulator
echo With no compiler named, g++ is used if it is on PATH, otherwise Visual Studio.
set "RESULT=0"
goto :finish

:finish
rem Keep the window open when started by double-clicking in Explorer, which
rem runs  cmd /c ""...\build.bat" "  : the command line ends in a space and a quote.
set "TAIL=%cmdcmdline:~-2%"
if "%TAIL:"=Q%"==" Q" pause
exit /b %RESULT%
