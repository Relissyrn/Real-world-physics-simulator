// =============================================================================
//  pendulum_sim.cpp  -  Double pendulum: real-world physics simulator (Windows)
// =============================================================================
//  Real-time graphical front-end for pendulum_physics.hpp:
//    * fixed-step RK4 integration, decoupled from the frame rate and running
//      at true real-time speed (1 simulated second = 1 second at x1.00)
//    * the pendulum's world in 3D (Direct3D 11, viewport3d.hpp), in the style
//      of Blender's viewport: the rig on a floor grid, orbit / pan / zoom,
//      numpad views and a navigation gizmo
//    * the interface in Direct2D and DirectWrite, drawn over the 3D view:
//      live readouts, energy chart, configuration-space plot, parameter
//      sliders, presets, and balls you can drag and throw with the mouse
//    * agent mode (key A): a policy trained with PPO (ppo_train.exe, rl/)
//      drives motors in the bearings to swing the pendulum up and balance it
//    * the hardware bench (key W): the pendulum driven by real parts, motors,
//      servos, drivers, computers, sensors and batteries, dragged onto its
//      joints and wired up on a board (hw/)
//    * the circuit lab (key E): a sheet on which circuits are drawn and run while
//      one draws them, with oscilloscope, analyses and programmable computers;
//      its engine (circuit/) solves Kirchhoff's laws with the parts' own equations
//    * the ball drop (key D): eight balls of different elastic force fall on
//      perfectly smooth asphalt (ball_drop.hpp)
//  Only Win32, Direct3D 11, Direct2D and DirectWrite are used. They ship with
//  Windows, so there is nothing else to install.
//
//  The program's parts are in app/: common.hpp and app.hpp declare them, and each app/*.cpp
//  holds one part (start-up, input, the 3D view, the panel, the charts, the map, the bench,
//  the circuit lab...).
//
//  Build: run build.bat, or
//    g++ -std=c++17 -O2 -msse2 -mfpmath=sse -mwindows -static pendulum_sim.cpp app/*.cpp circuit/*.cpp
//        -o DoublePendulum.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs
//  Run:   DoublePendulum.exe [policy.ckpt]   (a policy named here starts in agent mode)
// =============================================================================
#include "app/app.hpp"

using dpapp::App;

// =============================================================================================
int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCmd) {
    std::wstring policy;  // DoublePendulum.exe [policy.ckpt]
    int          argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        if (argc >= 2) policy = argv[1];
        LocalFree(argv);
    }
    App app;
    if (!app.init(instance, showCmd, policy)) return 1;
    MSG msg{};
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return static_cast<int>(msg.wParam);
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        app.frame();
        app.idle();
    }
}
