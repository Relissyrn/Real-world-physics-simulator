@echo off
rem ===========================================================================
rem  build.bat - builds the double pendulum simulator, the PPO trainer, their
rem              checks, the comparisons with real pendulums, balls and motors,
rem              and the diagnostics of how the agent learns
rem
rem    build.bat          use g++ (MinGW-w64) if it is on PATH, else Visual Studio
rem    build.bat gcc      use g++
rem    build.bat msvc     use Visual Studio (cl.exe), found automatically
rem    build.bat test     also run the checks after building: the physics, the
rem                       hardware, the circuits, the PPO agent and the simulator
rem                       program itself
rem    build.bat strict   treat compiler warnings as errors (as the GitHub checks do)
rem                       (combine freely, e.g.  build.bat msvc strict test)
rem
rem  Output: DoublePendulum.exe (the simulator), ppo_train.exe (trains the
rem          agent), physics_tests.exe, rl_tests.exe and app_tests.exe (the checks),
rem          reality_check.exe (compares the default physics with real pendulums),
rem          drop_test.exe (drops balls of different elastic force on asphalt),
rem          hardware_tests.exe (the simulated motors, drivers and computers
rem          against data sheets and the laws of physics),
rem          circuit_tests.exe (the circuit lab against the laws of electricity,
rem          textbook results and data sheets),
rem          learning_check.exe (does the agent really learn, does it cheat?).
rem  smoke_test.ps1 then starts the simulator, closes it and checks it ran.
rem
rem  Keep this file's Windows line ends (CR LF): with others cmd can miss a label,
rem  and a build that failed looked like one that worked.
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
rem The source files compile side by side, each in a process of its own (the simulator is in
rem app\*.cpp, its circuit lab in circuit\*.cpp: see pendulum_sim.cpp); then the programs are
rem linked.
set "OUT=obj\gcc"
if not exist "%OUT%" mkdir "%OUT%"
del /q "%OUT%\*.o" "%OUT%\*.log" "%OUT%\*.done" 2>nul
set /a COUNT=0
set "APPOBJS="
for %%F in (app\*.cpp) do call set "APPOBJS=%%APPOBJS%% %OUT%\%%~nF.o"
set "CKTOBJS="
for %%F in (circuit\*.cpp) do call set "CKTOBJS=%%CKTOBJS%% %OUT%\%%~nF.o"
if not defined NUMBER_OF_PROCESSORS set "NUMBER_OF_PROCESSORS=4"
set "MOST=%NUMBER_OF_PROCESSORS%"
echo   compiling, %MOST% files at a time
for %%F in (app\*.cpp circuit\*.cpp pendulum_sim.cpp app_tests.cpp ppo_train.cpp physics_tests.cpp rl_tests.cpp reality_check.cpp drop_test.cpp hardware_tests.cpp circuit_tests.cpp learning_check.cpp) do call :gcc_compile %%F
:gcc_wait
set /a DONE=0
for %%D in ("%OUT%\*.done") do set /a DONE+=1
if %DONE% LSS %COUNT% (
    ping -n 2 127.0.0.1 >nul
    goto :gcc_wait
)
for %%L in ("%OUT%\*.log") do if %%~zL GTR 0 type "%%L"
findstr /m /c:"failed" "%OUT%\*.done" >nul && goto :failed
set "LIBS=-ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs -lgdi32 -lws2_32"
echo   DoublePendulum.exe
g++ -mwindows -static %OUT%\pendulum_sim.o %APPOBJS% %CKTOBJS% -o DoublePendulum.exe %LIBS% || goto :failed
echo   app_tests.exe
g++ -static %OUT%\app_tests.o %APPOBJS% %CKTOBJS% -o app_tests.exe %LIBS% || goto :failed
echo   ppo_train.exe
g++ -static %OUT%\ppo_train.o -o ppo_train.exe || goto :failed
echo   physics_tests.exe
g++ -static %OUT%\physics_tests.o -o physics_tests.exe || goto :failed
echo   rl_tests.exe
g++ -static %OUT%\rl_tests.o -o rl_tests.exe || goto :failed
echo   reality_check.exe
g++ -static %OUT%\reality_check.o -o reality_check.exe || goto :failed
echo   drop_test.exe
g++ -static %OUT%\drop_test.o -o drop_test.exe || goto :failed
echo   hardware_tests.exe
g++ -static %OUT%\hardware_tests.o -o hardware_tests.exe || goto :failed
echo   circuit_tests.exe
g++ -static %OUT%\circuit_tests.o %CKTOBJS% -o circuit_tests.exe || goto :failed
echo   learning_check.exe
g++ -static %OUT%\learning_check.o -o learning_check.exe || goto :failed
goto :built

rem One file: it starts as soon as fewer than MOST others are being compiled.
:gcc_compile
set /a BUSY=COUNT
for %%D in ("%OUT%\*.done") do set /a BUSY-=1
if %BUSY% GEQ %MOST% (
    ping -n 2 127.0.0.1 >nul
    goto :gcc_compile
)
set /a COUNT+=1
start "" /b cmd /c "g++ %FLAGS% -c %1 -o %OUT%\%~n1.o >%OUT%\%~n1.log 2>&1 && (echo ok>%OUT%\%~n1.done) || (echo failed>%OUT%\%~n1.done)"
exit /b 0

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
rem /MP compiles the files at once, on every processor; then the programs are linked.
set "OUT=obj\msvc"
if not exist "%OUT%" mkdir "%OUT%"
del /q "%OUT%\*.obj" 2>nul
set "APPOBJS="
for %%F in (app\*.cpp) do call set "APPOBJS=%%APPOBJS%% %OUT%\%%~nF.obj"
set "CKTOBJS="
for %%F in (circuit\*.cpp) do call set "CKTOBJS=%%CKTOBJS%% %OUT%\%%~nF.obj"
echo   compiling, in parallel
cl %FLAGS% /MP /c pendulum_sim.cpp app_tests.cpp ppo_train.cpp physics_tests.cpp rl_tests.cpp reality_check.cpp drop_test.cpp hardware_tests.cpp circuit_tests.cpp learning_check.cpp app\*.cpp circuit\*.cpp /Fo%OUT%\ >build.log || (type build.log & goto :failed)
echo   DoublePendulum.exe
cl /nologo %OUT%\pendulum_sim.obj %APPOBJS% %CKTOBJS% /Fe:DoublePendulum.exe /link /SUBSYSTEM:WINDOWS >build.log || (type build.log & goto :failed)
echo   app_tests.exe
cl /nologo %OUT%\app_tests.obj %APPOBJS% %CKTOBJS% /Fe:app_tests.exe >build.log || (type build.log & goto :failed)
echo   ppo_train.exe
cl /nologo %OUT%\ppo_train.obj /Fe:ppo_train.exe >build.log || (type build.log & goto :failed)
echo   physics_tests.exe
cl /nologo %OUT%\physics_tests.obj /Fe:physics_tests.exe >build.log || (type build.log & goto :failed)
echo   rl_tests.exe
cl /nologo %OUT%\rl_tests.obj /Fe:rl_tests.exe >build.log || (type build.log & goto :failed)
echo   reality_check.exe
cl /nologo %OUT%\reality_check.obj /Fe:reality_check.exe >build.log || (type build.log & goto :failed)
echo   drop_test.exe
cl /nologo %OUT%\drop_test.obj /Fe:drop_test.exe >build.log || (type build.log & goto :failed)
echo   hardware_tests.exe
cl /nologo %OUT%\hardware_tests.obj /Fe:hardware_tests.exe >build.log || (type build.log & goto :failed)
echo   circuit_tests.exe
cl /nologo %OUT%\circuit_tests.obj %CKTOBJS% /Fe:circuit_tests.exe >build.log || (type build.log & goto :failed)
echo   learning_check.exe
cl /nologo %OUT%\learning_check.obj /Fe:learning_check.exe >build.log || (type build.log & goto :failed)
del /q build.log 2>nul
goto :built

rem ---- Results ----------------------------------------------------------------
:built
echo Built DoublePendulum.exe, ppo_train.exe, physics_tests.exe, hardware_tests.exe, circuit_tests.exe, rl_tests.exe, app_tests.exe, reality_check.exe, drop_test.exe and learning_check.exe
if defined RUNTESTS (
    echo.
    .\physics_tests.exe || goto :failed
    echo.
    .\hardware_tests.exe || goto :failed
    echo.
    .\circuit_tests.exe || goto :failed
    echo.
    .\rl_tests.exe || goto :failed
    echo.
    .\app_tests.exe || goto :failed
)
echo.
echo Start DoublePendulum.exe to run the simulator; press A there for the PPO agent, W for the hardware bench, E for the circuit lab, D for the ball drop.
echo Train a new agent with ppo_train.exe (ppo_train help lists the options).
echo Compare the default physics with real pendulums with reality_check.exe.
echo Drop balls of different elastic force on smooth asphalt with drop_test.exe.
echo Check whether the agent really learns to balance or cheats on its reward with learning_check.exe.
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
echo   test   run the checks after building: physics, hardware, circuits, PPO agent, simulator
echo With no compiler named, g++ is used if it is on PATH, otherwise Visual Studio.
set "RESULT=0"
goto :finish

:finish
rem Keep the window open when started by double-clicking in Explorer, which
rem runs  cmd /c ""...\build.bat" "  : the command line ends in a space and a quote.
set "TAIL=%cmdcmdline:~-2%"
if "%TAIL:"=Q%"==" Q" pause
exit /b %RESULT%
