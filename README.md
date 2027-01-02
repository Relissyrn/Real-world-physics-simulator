# Double Pendulum: a real-world physics simulator

A real-time, interactive simulator of a physical double pendulum. Each arm is a solid aluminium rod with a solid steel
ball on its end. The bearings have friction and the air has drag. The motion is integrated accurately enough that
energy is conserved to about 1 part in 10⁹ over a minute of chaotic swinging, and every result is checked against
known physics by a test suite.

It also comes with a **reinforcement-learning agent**: motors in the two bearings, driven by a neural network
trained with **PPO** (proximal policy optimisation), written from scratch in C++ with no libraries. The agent
swings the pendulum up from hanging and balances it upside down, and if you throw it off balance, it catches it
again.

And it has a **hardware bench**: drag real motors, servos, drivers, Arduinos, Raspberry Pis, encoders and batteries onto
the pendulum, wire them up, change any of their values while they run, and see whether they can drive it.

There is a **circuit lab** too: draw a circuit, and it works while you draw it. Its currents obey the laws of
electricity, its parts have the numbers and the limits of real ones, and Raspberry Pis, Arduinos, a Pico and an ESP32
run your Python or C++ in it. They can look through cameras, run neural networks, the agent above among them, and talk to
each other and to your browser by Wi-Fi.

It grew out of the prototype `sim1.cpp`, which is left unchanged for reference.

![The simulator running the prototype's set-up](screenshot.png)

![Agent mode: the PPO policy swinging the pendulum up; the arcs show the motor torques](screenshot_agent.png)

## Run it

Double-click **`DoublePendulum.exe`**. It runs on Windows 10 and 11 with nothing to install. The pendulum's world
is drawn in 3D with Direct3D 11, in the style of Blender's 3D viewport, and the panel and charts with Direct2D and
DirectWrite. All of them are part of Windows. Without a suitable graphics card, Windows' software renderer (WARP)
draws the 3D view instead.

The simulation starts with the prototype's set-up (1 kg balls on 1 m weightless rods, released from 90° / 90°).
Drag a ball to put it somewhere else, or release it while moving the mouse to throw it. Drag anywhere else in the
3D view to look at the pendulum from another side.

A set-up file (`.dpsetup`) opens when it is dropped on the window or named on the command line
(`DoublePendulum.exe "Moon swing.dpsetup"`), and so does a circuit (`.circuit`); see
[Saving and sharing](#saving-and-sharing).

Press **`A`** to hand the pendulum to the trained agent (`policy.ckpt`). To train your own, run **`ppo_train.exe`**
(see [The PPO agent](#the-ppo-agent)).

Press **`W`** for the hardware bench, where real motors, computers and batteries drive the pendulum (see
[Hardware bench](#hardware-bench)).

Press **`E`** for the circuit lab, where circuits work while you draw them, with a Raspberry Pi in them if you like (see
[Circuit lab](#circuit-lab)).

Press **`D`** to watch eight balls of different elastic force fall on perfectly smooth asphalt instead (see
[Ball drop](#ball-drop)).

## Build it

```bat
build.bat            :: builds with g++ (MinGW-w64) if it is on PATH, otherwise with Visual Studio
build.bat test       :: ...and runs the checks: physics, hardware, circuits, PPO agent, the simulator itself
build.bat strict     :: treats compiler warnings as errors (combine: build.bat msvc strict test)
build.bat msvc       :: forces Visual Studio; "gcc" forces g++
```

Or by hand:

```bat
:: MinGW-w64 g++
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -mwindows -static pendulum_sim.cpp app\*.cpp circuit\*.cpp -o DoublePendulum.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs -lgdi32 -lws2_32
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static ppo_train.cpp -o ppo_train.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static physics_tests.cpp -o physics_tests.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static rl_tests.cpp -o rl_tests.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static reality_check.cpp -o reality_check.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static drop_test.cpp -o drop_test.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static hardware_tests.cpp -o hardware_tests.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static circuit_tests.cpp circuit\*.cpp -o circuit_tests.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static learning_check.cpp -o learning_check.exe
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -static app_tests.cpp app\*.cpp circuit\*.cpp -o app_tests.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs -lgdi32 -lws2_32

:: Visual Studio (Developer Command Prompt)
cl /std:c++17 /O2 /EHsc /utf-8 /MP pendulum_sim.cpp app\*.cpp circuit\*.cpp /Fe:DoublePendulum.exe /link /SUBSYSTEM:WINDOWS
cl /std:c++17 /O2 /EHsc ppo_train.cpp /Fe:ppo_train.exe
cl /std:c++17 /O2 /EHsc physics_tests.cpp /Fe:physics_tests.exe
cl /std:c++17 /O2 /EHsc rl_tests.cpp /Fe:rl_tests.exe
cl /std:c++17 /O2 /EHsc reality_check.cpp /Fe:reality_check.exe
cl /std:c++17 /O2 /EHsc drop_test.cpp /Fe:drop_test.exe
cl /std:c++17 /O2 /EHsc hardware_tests.cpp /Fe:hardware_tests.exe
cl /std:c++17 /O2 /EHsc /utf-8 /MP circuit_tests.cpp circuit\*.cpp /Fe:circuit_tests.exe
cl /std:c++17 /O2 /EHsc learning_check.cpp /Fe:learning_check.exe
cl /std:c++17 /O2 /EHsc /utf-8 /MP app_tests.cpp app\*.cpp circuit\*.cpp /Fe:app_tests.exe
```

`-msse2 -mfpmath=sse` matters for **32-bit** g++ (i686). Its default x87 maths keeps some results in 80-bit
registers, so the same calculation can round differently depending on the optimiser. With SSE2 the arithmetic is
plain IEEE double, as on 64-bit builds, which already use SSE2. The flags are harmless there.

All the programs compile without warnings with g++ 15 (`-Wall -Wextra -Wpedantic -Wshadow`) and with MSVC 2022
(`/W4 /permissive-`).

## Using the simulator

| Input | Action |
|---|---|
| Drag a ball | Move it; release while moving to **throw** it (the release speed is measured from the mouse) |
| Drag a slider | Change a parameter; the pendulum keeps swinging with the new values |
| Mouse wheel on a slider | Fine adjustment (hold Shift or Ctrl for finer steps) |
| Double-click a slider | Back to the preset's value |
| Click a slider's value | **Type** an exact value (see below) |
| Rest the mouse on a slider or a button | A **tooltip** says what it does, the slider's range and its real-world mark |
| `Space` | Pause / resume |
| `R` | Restart from the initial position (after a throw: replay the throw) |
| `S` or `→` / `←` | Step 1/60 s forward / back (pauses); with `Shift`, a whole second |
| Drag along the energy chart | **Rewind**: show the run at any moment of the last minute, and let go to replay it from there (see [Rewind](#rewind)) |
| `End` | Back to now, after rewinding |
| `1` – `6` | Load a preset |
| `A` | Agent mode on / off: the PPO policy drives motors in both bearings (see [The PPO agent](#the-ppo-agent)) |
| Drop a `.ckpt` file on the window | Run that policy in agent mode |
| `I` | Switch integrator: RK4 / Euler–Cromer / Euler |
| `T` / `C` | Toggle the trails / clear the trails and the plots |
| `F` | **Arrows** on the balls on / off: velocity, weight and the arms' pull |
| `K` | **Chaos**: 8 copies with ball 2 started 0.001°–0.008° off, to watch them split (see [Chaos side by side](#chaos-side-by-side)) |
| `M` | **Map of chaos**: how soon an arm goes over the top, from every pair of starting angles; click it to start there (see [Map of chaos](#map-of-chaos)) |
| `D` | **Ball drop**: eight balls of different elastic force fall on perfectly smooth asphalt; again: back to the pendulum (see [Ball drop](#ball-drop)) |
| `W` | **Hardware bench**: drive the pendulum with motors, servos, computers and batteries; again: back to the pendulum (see [Hardware bench](#hardware-bench)) |
| `E` | **Circuit lab**: draw circuits that work while you draw them, with mini-computers in them; again: back to the pendulum (see [Circuit lab](#circuit-lab)) |
| `P` | **Poincaré section** in the configuration chart, instead of the path (or click *Poincaré* on its heading; see [Poincaré section](#poincaré-section)) |
| `Ctrl`+`S` / `Ctrl`+`O` | **Save** the set-up and the moment shown as a `.dpsetup` file / **open** one (or drop it on the window) |
| `Ctrl`+`E` | **Export** the run's data as CSV: a row every 10 ms, up to the last 10 minutes |
| `Ctrl`+`Z` / `Ctrl`+`Y` | **Undo** / redo a change (also `Ctrl`+`Shift`+`Z`; see [Undo](#undo)) |
| `L` | **Light or dark theme** (or *Light* / *Dark* on the panel's subtitle) |
| `Ctrl`+`=` / `Ctrl`+`-` / `Ctrl`+`0` | **Text size**: larger / smaller / 100% (or *A+* / *A−*; see [Theme and text size](#theme-and-text-size)) |
| `Ctrl`+`C` / `Ctrl`+`V` | Copy the set-up as one line of text, to paste in a message / open a set-up pasted |
| `F12` | Save a **picture** of the window as a PNG in *Pictures\Double Pendulum*, and copy it to the clipboard |
| `Shift`+`F12` | Record a 4-second **GIF** of the 3D view (press again to stop sooner); it is saved there too, and copied as a file |
| `G` | **Ghosts** on / off: see-through copies of the arms 0.05, 0.1 … 0.3 s ago |
| `B` | **Motion blur** on / off (on at the start) |
| `+` / `−` | Faster / slower time (0.05× to 4× real time). These are the keys next to `0`: the numpad's zoom the view |
| `Tab` | **Focus mode**: hide / show the side panel and the plots, so the 3D view fills the window and the pendulum is about 1.4 times larger. The last button under the gizmo does the same |
| `F11` | Full screen on / off (`Esc` also leaves it). Together with focus mode, the 3D view has the whole screen |
| `H`, `F1`, `Esc` | Show / hide the help |

Clicking a slider's value turns it into a box, with the value selected so that what you type replaces it.
`Enter` sets it, `Esc` leaves it as it was, and `Tab` (or `↓`) sets it and goes on to the next slider (`Shift` +
`Tab` or `↑`: the previous one). A number on its own is in the unit shown; other units work too: `50 cm`,
`250 g`, `2 ms`, `150 %` for the time scale, and a decimal comma is read as a point. Some values have names:
gravity takes `Moon` (1.62 m/s²), `Mars`, `Venus`, `Jupiter` or `Earth`, and air density `vacuum` or `sea level`.
A value outside the slider's range is kept at its end, with a note saying so. While a box is open, keys type
into it rather than act as shortcuts.

The 3D view moves as Blender's does:

| Input | Action |
|---|---|
| Drag in the view (not on a ball), or drag with the middle button | **Orbit** around the pendulum; with `Alt` this works over a ball too |
| `Shift` + drag, or drag with the right button | **Pan** |
| `Ctrl` + drag, or the mouse wheel | **Zoom** (`Ctrl` + wheel pans sideways, `Shift` + wheel up and down) |
| Numpad `1`, `3`, `7` | Front, right and top view (with `Ctrl`: back, left and bottom); numpad `9` turns to the opposite view |
| Numpad `2`, `4`, `6`, `8` | Orbit in 15° steps (with `Ctrl`: pan) |
| Numpad `5` | Perspective / orthographic. The axis views switch to orthographic by themselves, and orbiting away switches back |
| Numpad `0` | Back to the camera view the program starts with |
| `Home`, numpad `.` | Frame the whole pendulum |
| Numpad `+` / `−` | Zoom in / out |
| The gizmo (top right) | Click an axis ball to view the pendulum from that side (click it again for the opposite side); drag it to orbit. The buttons under it zoom or pan when dragged, return to the camera view, switch perspective / orthographic, and switch focus mode on and off |

The view shows the pendulum as large as it can while keeping in view everywhere its balls can reach with the
energy it has. A ball can rise only as high as that energy lifts it, so a gentle swing fills the view, while a
pendulum with the energy to flip over the top gets room for the whole circle. Nothing leaves the view, whether it
swings, flips or balances upright. The view is framed when the pendulum starts, is thrown or is changed, and it
stays put as friction slows the pendulum down. In agent mode the motors can take the pendulum anywhere, so the view
follows it instead, about 1.8 times larger than with room for the whole circle. It keeps in view where the
pendulum has been over the last tenth of a second and where the
agent will take it over the next 0.3 seconds (the program works that out by running the agent ahead on a copy of
the simulation; at a faster time scale the view takes in more of the motion). So the view rises with the pendulum
as the agent swings it up; it widens quickly when a throw needs more room and closes in again slowly, and the
stand stays in the middle of it. Once the pendulum has balanced upright for a second, the view stays still on it,
with the top of the stand at the bottom of the view, through any nudge the agent recovers from at once; it follows
the pendulum again as soon as it leaves upright or
moves fast, as when you throw it off balance or reset it. Until you pan or zoom, the view keeps the pendulum
framed this way. Home brings that back.

**On screen:** the pendulum to scale on a stand, in 3D, with 3.5-second trails of both balls. The balls are
polished steel, each with a band of its arm's colour (orange for arm 1, cyan for arm 2) painted round it across the
rod; the rods are brushed aluminium, and weightless rods are drawn as thin steel wires. Faint arcs show
how far round each ball can swing with the energy the pendulum has: ball 1 on its circle, and ball 2 with the arms
in line. They close into circles when it can go over the top. Its parts cast soft shadows on the floor, and the
stand is shaded where it meets the floor and where the post stands on the plate, as ambient occlusion would. As in
Blender, the floor has a grid with the red X and green Y axes, the 3D cursor marks the world origin, and the view's
name is at the top left, with the set-up's name under it; an orthographic view also gives the grid's scale there
(*Meters*, *10 Centimeters*...), and in focus mode the time is shown there too, as the panel is hidden. At the
bottom left is what is simulated: the preset's description (in agent mode,
the policy and its training), the balls and rods, gravity, air, bearing friction and the motors. The side panel
shows angles, angular velocities, ball speeds, how many times each arm has flipped over the top, and the energy
(kinetic, potential, lost to friction and drag). It also shows the **energy-balance error**, the simulation's own
measure of its numerical accuracy: green below 10⁻⁶, amber below 10⁻³, red above.
At the bottom are a 20-second energy chart and the configuration-space path (θ₂ against θ₁). The panel also shows
the periods of the two small-swing normal modes for the current parameters.

**A calm panel.** Click the *Motion*, *Energy* or *Parameters* heading to fold that section away; folded, its heading
shows a summary instead (both angles, in the arms' colours; the mechanical energy, and the energy-balance error
if it is not green; the arms' lengths and the balls' masses), and the panel's text grows a little into the room.
*Energy* starts folded, since the energy chart's legend shows the same energies. While the run plays, values show
fewer decimals (whole degrees, tenths of rad/s and m/s, energies to three figures), so they do not flicker; paused,
they show all of them.

**Trails.** Each ball leaves a trail of the last 3.5 seconds, fading and thinning with age and coloured by the
ball's speed: purple where it is slow (at the turning points), through pink and orange, to yellow at its fastest.
The colours are the warm part of the *plasma* scale, which looks evenly spaced, and both trails use one scale,
shown at the top left: from 0 to the speed a ball would reach falling the pendulum's whole height, rounded up
(10 m/s for the 2 m prototype). Faster than that, in agent mode, stays yellow. The trails start again when an arm's
length changes, since the old path no longer fits.

### Chaos side by side

The double pendulum is **chaotic**: two runs that start almost the same agree for a while, then go their own ways.
`K` shows it. Eight copies of the pendulum start with ball 2 nudged 0.001°, 0.002° ... 0.008° from where it is, and
swing along with it, with the same parameters, integrator and time step. At first only one pendulum shows: a copy
appears, in its own colour and with a short trail, once it is a few pixels away. A card at the top left plots, on a
log scale, the largest angle between any copy's arm and the pendulum's, from 0.001° to 180°: it wobbles about as the
arms swing, then climbs along a straight line, which is what exponential growth looks like on a log scale. The card
says how long the copies stayed within 1° of the pendulum, and how fast they parted: the time for the gap to grow
tenfold, from a straight line fitted to its last climb from 0.01° to 1° (ln 10 divided by that time estimates the
pendulum's largest **Lyapunov exponent**). From the prototype's 90° / 90° release they stay within 1° for about
7.5 s, and the gap grows tenfold about every second.

The copies start again from wherever the pendulum is put: a restart, a preset, a drag, a rewind or an opened set-up.
They are for the free pendulum, so starting the agent turns them off. Nine pendulums cost little: the GPU does a
few percent more.

### Poincaré section

`P`, or *Poincaré* on the configuration chart's heading, shows a **Poincaré section** there instead of the path:
a dot at arm 2's angle and angular velocity (θ₂ across, ω₂ up) each time arm 1 swings forward through straight
down (θ₁ = 0, ω₁ > 0), found between the two time steps around it. A path that winds through four dimensions
becomes a pattern of dots: a periodic motion comes back to the same few dots (the *Normal mode* preset gives one),
a regular one draws closed curves (released from 40° / 0°, two neat arcs), and a chaotic one sprays dots over an
area (the prototype's 90° / 90° release fills a whole region). With friction, as in the *Lab rig*, the dots
spiral in as the energy drains away.

Arm 1 swings through straight down only every second or two, so the dots come from a copy of the run stepped on
ahead of it, for a few milliseconds each frame while the section shows: the same parameters, integrator and time
step, so the very same motion. It gathers about a thousand crossings in ten seconds, up to 20,000 or 10 hours of
simulated time. The heading of the plot gives how many, and how far ahead the copy has got. The section starts
again when the pendulum is put somewhere else (a restart, a preset, a drag, an opened set-up) or the parameters
change; a rewind keeps it, as the run replays exactly. It is not shown in agent mode, where the motors respond to
each moment and no copy can run ahead.

### Map of chaos

`M` opens a map over the 3D view: the pendulum released at rest from every pair of starting angles, θ₁ across
and θ₂ up, each from −180° to 180°, coloured by how soon an arm first goes over the top. Yellow is at once,
through orange and pink, to purple after a minute; black where neither arm went over within 60 s; slate where
it never can, because the pendulum has too little energy (its edge is exact: released at rest, an arm can only
go over the top if the potential energy is at least the least it has with that arm straight up). Between the
smooth lobes run the fine filaments where the pendulum is chaotic: neighbouring starts go over the top at quite
different times.

The map is computed on the graphics card, by a compute shader that runs 147,456 pendulums at once (384 × 384)
with the parameters on the panel, friction and air drag included, a few hundred steps each frame, so the picture
fills in as their time runs on; for the prototype it takes about a second. Moving a slider or loading a preset
computes it again. Pointing at it reads out the angles and what happens there, the ring marks where the
pendulum started, and a click starts the pendulum from that very pixel's angles, as a set-up of its own.

The map is in single precision, with a coarser time step than the simulation itself (4.8 ms for the prototype).
Checked against the simulation's own double-precision runs on a sample of 400 starts, both agree on which arm goes
over and when (within 0.05 s) for 95% of them, and for every one that goes over within 5 s. The others lie in
the chaotic filaments, where any difference grows until the two runs part, as the copies of `K` show; there a
started run can go over at another time than the map says. It needs a Direct3D 11 graphics card.

### Ball drop

`D` (or *Ball drop* on the panel) lets go of eight balls of different elastic force, from a soft squash ball to solid
steel, over a slab of perfectly smooth asphalt. The pendulum waits meanwhile, exactly as it was left, and `D` or `Esc`
goes back to it.

![Eight balls after their first bounce on perfectly smooth asphalt, with a mark where each one got to](screenshot_drop.png)

The first touch is over in 0.2 to 9 ms, so it is shown in slow motion: just before it, the time slows down 235 times, and
it picks up again after it. Arrows on the balls are their elastic forces, all to one scale, and marks stay where each
ball got to the first time. The balls are drawn round and at their real sizes (tiny ones a little larger, to be seen):
the part that is squashed sinks into the asphalt. The steel ball leaves a dent there.

The panel lists how hard each ball pushes back when squashed by 1 mm, its peak force, how deep it is squashed, how long
it touches the asphalt and how high it comes back. Click a ball, in the view, the list or the force chart, to see its
bounce up close: the slow motion is then set for its touch alone (11,700 times slower for the steel ball), and the panel
says where its energy went: back up with the ball, into heat in the ball, into the asphalt or into the air.

The left chart shows the heights over time, a lane for each ball: drag along it to go to any moment. The right one shows
the elastic force against the squash: the steeper the curve, the stiffer the ball. The thin curves are the balls springing
back with less force than they were pressed in with, and the area between the two is the energy lost.

The sliders set the height (0.1 to 3 m), gravity, the air (at sea level here, while the pendulum starts in a vacuum) and
the pressure in the basketball (type it in psi, bar or kPa): a change lets the balls go again. The time scale works as for
the pendulum.

| Input | Action |
|---|---|
| Click a ball, or `1` – `8` | Its bounce up close; again, or `Esc`: all the balls |
| `Space` | Pause / resume; once the balls lie still, drop them again |
| `R` | Drop them again |
| `S` or `→` / `←` | Step one frame on / back (pauses): 1/60 s, or less in slow motion; with `Shift`, 60 frames |
| Drag along the height chart | Go to any moment (`End`: to where they lie still) |
| `M` | Slow motion on / off |
| `F` | The arrows for the elastic forces on / off |

The view, the window, the text size, the theme, the pictures and the time scale have the same keys as for the pendulum.
What the bounces are worked out from, and how close they come to measured ones, is in
[Balls on perfectly smooth asphalt](#balls-on-perfectly-smooth-asphalt).

### Hardware bench

`W` (or *Hardware bench* on the panel) opens a bench where real parts drive the pendulum: a motor or a servo on each
joint, the drivers that feed them, a small computer that runs the program, sensors, and a battery or a mains supply. Each
part is simulated from its data sheet while the pendulum moves. A motor that is too weak, a driver that is too small or a
computer that is too slow fails here as it would on a table. The pendulum without hardware waits meanwhile, exactly as it
was left, and `W` or `Esc` goes back to it.

![The hardware bench: two gearmotors, H-bridges, an Arduino Uno and a LiPo battery hold a pose. A heavier motor was just dropped on the elbow, and the review warns that the one on the shoulder will get too hot](screenshot_bench.png)

The shelf at the left has six rigs to start with (`1` – `6`), and 54 parts:

| Shelf | Parts |
|---|---|
| Motors | brushed gearmotors (three Pololu 37D, a 25D, a maxon RE 30), a brushless maxon EC 45 flat, NEMA 17 and 23 steppers |
| Servos | hobby servos (SG90, MG996R, DS3218), bus servos (Feetech STS3215, Dynamixel AX-12A, XL430, XM430 and XM540), walking robots' actuators (CubeMars AK60-6 and AK80-9) |
| Drivers | H-bridges (TB6612FNG, L298N, VNH5019, BTS7960), servo amplifiers (maxon ESCON 50/5, moteus r4, ODrive S1), stepper drivers (A4988, DRV8825, TMC2209, TB6600) |
| Computers | Arduino Uno and Nano, Raspberry Pi Pico, ESP32, STM32 Nucleo, Teensy 4.1, Raspberry Pi Zero 2 W and 5, Jetson Orin Nano |
| Sensors | magnetic, capacitive and optical encoders (AS5600, AS5048A, AMT102-V, E6B2-CWZ6C), a potentiometer, a gyroscope (MPU-6050) |
| Power | NiMH cells, LiPo batteries, mains supplies from 6 to 48 V, a laboratory supply |

**Putting it together.** Drag a part from the shelf onto a joint of the pendulum, onto the board under the view, or onto
a part of its kind to take its place. A click on the shelf adds it too. It comes wired up as far as it goes. To wire
parts yourself, drag from one of the dots on their cards to another: those the wire fits light up, and where it does not
fit, a note says why. Each card shows how its part is doing: a motor's torque, current and temperature, a battery's
voltage, how often the computer gets round its loop.

**Changing it.** Click a part, and the panel has its values as sliders: a motor's peak torque, speed and gear ratio, and
behind *more values* its friction, play, winding or heating. A value can be typed in the usual units (`11 kg cm`,
`10 rad/s`, `800 mA`, `12 bit`), and `[` and `]` go through the models. Everything can be changed while it runs, and every
change is one step to undo.

**In the view** the motors sit on their joints at their real sizes, and the cables run as they are wired. Drag a motor to
the other joint, and the two change places; drag it onto the shelf to take it off. Where the program holds a pose, a ring
shows where the end of the arms is to go: drag it, and they follow. Pull at a ball while it runs to feel the motors
push back. The scope at the bottom left shows the angles, torques, currents or winding temperatures of the last 10
seconds; drag along it to rewind.

**The program** runs on the computer you chose, as often as that manages:

| Mode | What it does |
|---|---|
| Off | Nothing: the motors let go |
| Hold | Each arm goes to its angle and stays there |
| Balance | Swings the arms up and balances them on end; a motor on the shoulder is enough |
| Follow | The arms swing to a beat |
| Manual | Each motor gets the share of its torque you choose |

*Tunes itself* works its gains out from the motors and the arms, *Knows the arms* adds the torque their weight and motion
need, and *Spares the parts* keeps the windings below the temperature they stand and the torque below what the gears do.
Switch one off to see what it is good for.

**The review** at the bottom of the panel says what keeps the hardware from doing what the program asks, the worst
first: a wire that is missing, a supply of the wrong voltage, a servo that does not reach, a motor that is too weak, or
too hot after eight seconds, an Arduino that cannot get round its loop in time. Most findings have a button that puts
them right.

| Input | Action |
|---|---|
| Drag a part from the shelf | Onto a joint or the board; onto a part of its kind: in its place |
| Click a part | On the shelf: add it. On the board or in the view: its values on the panel |
| Drag a card | Move it; onto the shelf: take it off the bench |
| Drag from a dot | Connect two parts; drag a wire's end away to unplug it |
| `[` / `]` | The model before or after it in the catalogue |
| `Delete` / `Ctrl`+`D` | Take the part or the wire picked away / another one like it |
| Drag the ring; a ball (with `Ctrl`, the one in the ring) | Where the arms are to go; pull at it |
| Wheel, drag the board, double-click it | Zoom, move and show all of the board; drag its upper edge for more room |
| `Space` / `R` | Pause or resume / start again, everything cold |
| Drag along the scope | Rewind, as on the energy chart |

The other keys are the pendulum's. What is simulated, and how close it comes to the data sheets, is in
[Hardware against its data sheets](#hardware-against-its-data-sheets).

### Circuit lab

`E` (or *Circuit lab* on the panel) opens a workbench for electronics that fills the window: a shelf of parts, a sheet
to wire them on, instruments under it, and the values of what you pick at the right. The circuit is always switched on.
Put a part down, draw a wire or turn a knob, and the currents follow at once. The pendulum waits meanwhile, exactly as
it was left, and `E` or `Esc` goes back to it.

![The circuit lab: a Raspberry Pi 4 asks an A/D converter how warm a thermistor is. The scope shows the clock of its bus and the ten bits of the answer, 1001000110 = 582: 582/1023 of 3.3 V are the 1.88 V at the sensor](screenshot_lab.png)

`G` shows 73 ready circuits: first steps (an LED and its resistor, a voltage divider, a relay), power supplies,
amplifiers, oscillators, Chua's chaotic circuit, resonance, power through the air, echoes in a cable, three knobs that mix
any colour, and 53 with mini-computers: a weather station, a clock, a spirit level, a ring of lights, a rainbow from one
LED, a running text, a game on two lines of letters, a dial on a colour display, a GPS receiver, two computers that talk to
each other, an Arduino that measures for a Raspberry Pi, a lock with a code, a joystick that turns a head, a machine's
axis, a logbook on a memory card, a lamp with a remote control, a sine out of machine code, a Raspberry Pi at its Linux
prompt, a spectrum by NumPy, a camera and a network that read the digits you draw, a network that balances a double
pendulum, a lamp that a web page switches, a thermostat of three boards that know nothing of each other. Each says what
there is to see in it and what to try. The shelf has 108 kinds of parts, and 145 real components to choose for them:

| Shelf | Parts |
|---|---|
| Wiring | ground, labels (what has the same name is connected), notes, probes, voltmeters, ammeters |
| Basics | resistors, capacitors, electrolytics, inductors, transformers, potentiometers, switches, push buttons, thermistors, light sensors, fuses, crystals |
| Sources | batteries from a coin cell to a car's, a bench supply, mains and signal voltages, a function generator, a current source, solar panels, two ideal amplifiers |
| Diodes | 1N4148, 1N4007, 1N5408, UF4007, 1N5819, BAT85, six Zener diodes, LEDs in seven colours, RGB LEDs (milky or clear, with a common cathode or anode, on a KY-016 board) |
| Transistors | 2N3904, 2N3906, BC547B, BC557B, 2N2222A, BD139, BD140, TIP31C, TIP32C; the MOSFETs IRLZ44N, 2N7000, AO3400A, IRF540N, AO3401A, IRF9540N, BS250 |
| Chips | op-amps (LM358, MCP6002, TL072, NE5532, LM741), a comparator, the 555, voltage regulators (7805, 7812, AMS1117-3.3, LM317, LP2950), logic gates and flip-flops (74HC, 74LVC, CD4000), motor drivers (DRV8833, L298N, L293D, TB6612FNG), an A/D converter (MCP3008) |
| Computers | Raspberry Pi 5, 4 and Zero 2 W, Raspberry Pi Pico and Pico W, Arduino Uno and Nano, ESP32, ESP32-CAM, a Wi-Fi router |
| Displays | an OLED (SSD1306), text displays with two and four lines (HD44780), on two wires of a bus or bare with sixteen pins, a colour display (ST7735), an LED square, a banner and eight digits (MAX7219), four digits (TM1637), and strips, rings and squares of lights that each have their own colour (WS2812B) |
| Modules | climate (BME280), warmth and damp (DHT22, DHT11), a thermometer (DS18B20), tilt and turning (MPU-6050), light (BH1750), a clock (DS3231), a GPS receiver (NEO-6M), a power meter (INA219), converters (ADS1115, MCP4725), a servo driver (PCA9685), more pins (PCF8574), a memory (AT24C256), microSD cards on three kinds of boards, a keypad, a rotary encoder (KY-040), a joystick (KY-023), a motion sensor (HC-SR501), an infrared receiver (TSOP382, VS1838B) and six remote controls, cameras (Raspberry Pi's Camera Modules 1, 2 and 3, the ESP32-CAM's OV2640) |
| Loads | lamps, DC motors, servos, stepper motors with their drivers (28BYJ-48 and ULN2003, NEMA 17 and A4988), relays, a buzzer, a loudspeaker, an ultrasonic distance sensor, a double pendulum with a motor and an angle sensor (AS5048A) in each joint |
| Fields | coils, two coupled coils, plates and wires, all computed from their shape, and cables that waves run along |

**Drawing.** Drag a part from the shelf onto the sheet, or press `A` and type its name. Drag from a pin to draw a wire.
Drop a resistor on a wire, and it is in series there. What you move keeps its connections, and its wires find a way
round the other parts; if something new is joined all the same, a note says what. Values are typed as on a parts list
(`4.7k`, `4k7`, `100n`, `2M2`), set with a slider, or turned with `Shift` and the wheel over the part. Every change is
one step to undo.

**Seeing.** The colour of a wire is its voltage, and the dots on it run with its current. LEDs shine, lamps glow, motors
turn, relays pull. An RGB LED has the colour that its three crystals mix in the eye, also when a computer dims them with
pulses, and the panel names it: "orange, 5 cd". The letters of a bare text display can only be read while the knob at its
V0 pin stands right. Click a switch to turn it over, and hold a push button down. `V` writes the voltages and currents as
numbers, and `M` shows the magnetic field of all the currents as if the circuit lay on the table. The part you pick shows
its readings and how near it is to its limits.

**Measuring.** The instruments under the sheet show whatever you put a probe on, and the voltage, current or power of any
part:

| Instrument | What it does |
|---|---|
| Scope (`1`) | Up to eight traces over time, together or stacked, or against each other (*X against Y*). A repeating signal stands still by itself. Mean, RMS, peak to peak and frequency; drag to measure a time, drag with the right button to look back |
| Spectrum (`2`) | The frequencies in what the scope shows, and how much a signal is distorted |
| Response (`3`) | How the circuit follows a source at every frequency: gain and phase |
| Sweep (`4`) | The settled circuit while one value, or the temperature of the air, is turned from end to end: a transistor's curves, for example |
| Noise (`5`) | The noise at a trace, from the warmth of the resistors and the grains of the currents, and which parts it comes from |

**Mini-computers.** Pick a computer to see its program, its pins, its buses and its supply. A Raspberry Pi runs Python; a
Pico and the ESP32s run MicroPython or Arduino's C++; an Uno and a Nano run Arduino's C++. The program goes on step by step
with the circuit, as fast as it would on the real board, and the line it is at is marked. A pin is not a number but a
transistor with a resistance and a limit: what a program switches on, a current out of that pin has to drive. 5 V on a pin
of a Raspberry Pi destroys the pin, and a motor that pulls the supply down makes the computer start again. The console
under the program shows what it prints and takes what you type, and mistakes are told with their line.

A program is written as for the real board, with the libraries that people use there:

| | Raspberry Pi (Python) | Pico, ESP32 (MicroPython) | Uno, Nano, Pico, ESP32 (C++) |
|---|---|---|---|
| Pins, PWM, analog inputs | `gpiozero`, `RPi.GPIO`, `digitalio` | `machine` | `digitalWrite`, `analogRead`, `tone`, `Servo` … |
| I²C | `smbus2`, `busio` | `machine.I2C`, `SoftI2C`, `machine.I2CTarget` (a Pico that is called) | `Wire`, also as the one that is called |
| SPI | `spidev`, `busio` | `machine.SPI`, `SoftSPI` | `SPI` |
| Serial ports | `serial` | `machine.UART` | `Serial`, `Serial1`, `Serial2`, `SoftwareSerial` |
| RGB LEDs, colours | `RGBLED` of `gpiozero`, `colorzero`, `adafruit_rgbled` | `RGBLED` of `picozero` | `RGBLed` |
| One wire, light strips | `adafruit_dht`, `w1thermsensor`, `neopixel`, `rpi_ws281x` | `dht`, `onewire`, `ds18x20`, `neopixel` | `DHT`, `OneWire`, `DallasTemperature`, `Adafruit_NeoPixel` |
| Displays | `luma.oled`, `luma.lcd`, `luma.led_matrix`, `adafruit_ssd1306`, `RPLCD`, `adafruit_character_lcd`, `PIL` | `ssd1306`, `ST7735`, `max7219`, `tm1637`, `gpio_lcd`, `pico_i2c_lcd`, `framebuf` | `Adafruit_SSD1306`, `Adafruit_ST7735`, `LiquidCrystal`, `LiquidCrystal_I2C`, `LedControl`, `MD_Parola`, `TM1637Display` |
| Sensors, clocks … | Adafruit's CircuitPython libraries, `bme280`, `mpu6050`, `ina219`, `pynmea2` … | `bme280`, `imu`, `ds3231`, `ads1x15`, `micropyGPS` … | `Adafruit_BME280`, `MPU6050_light`, `RTClib`, `Adafruit_ADS1X15`, `TinyGPS++` … |
| Keys, knobs, stepper motors | `pad4pi`, `adafruit_matrixkeypad`, `RpiMotorLib`, `RotaryEncoder` and `MotionSensor` of `gpiozero` | `rotary_irq_rp2`, `rotary_irq_esp` | `Keypad`, `Encoder`, `RotaryEncoder`, `ESP32Encoder`, `Stepper`, `AccelStepper` |
| Remote controls | `evdev`, with the system's `ir-keytable` and `ir-ctl` | `ir_rx`, `ir_tx` | `IRremote`, `TinyIRReceiver`, `TinyIRSender`, `IRremoteESP8266` |
| Cameras, pictures | `picamera2`, `cv2`, `PIL`, `numpy` | `camera`, `acamera` (ESP32-CAM) | `esp_camera.h`, `img_converters.h`, `fb_gfx.h` (ESP32-CAM) |
| Neural networks | `onnxruntime`, `tflite_runtime`, `ai_edge_litert`, `cv2.dnn` | `microlite`, `ulab` | TensorFlow Lite Micro (`TensorFlowLite.h`, `Chirale_TensorFlowLite.h` …), `ArduTFLite`, `EloquentTinyML` |
| Wi-Fi: calls, web pages | `socket`, `requests`, `urllib`, `http.server`, `flask`, `websockets` … | `network`, `socket`, `requests`, `espnow`, `asyncio` | `WiFi.h`, `WebServer.h`, `HTTPClient.h`, `ESPAsyncWebServer.h`, `esp_http_server.h`, `WebSocketsServer.h`, `WiFiManager.h`, `esp_now.h` … |
| Messages (MQTT), the time | `paho.mqtt`, `ntplib` | `umqtt`, `ntptime` | `PubSubClient`, `AsyncMqttClient`, `ArduinoJson`, `configTime`, `NTPClient` |
| Files | `open`, `json`, `csv`, `zlib`, `gzip` | `open`, `vfs`, `sdcard`, `machine.SDCard`, `esp32.NVS` | `SD`, `SD_MMC`, `LittleFS`, `SPIFFS`, `Preferences`, `EEPROM` |
| Side by side | `threading`, `asyncio` | `_thread`, `asyncio`, `Timer` | an ESP32's tasks on its two cores, with queues, semaphores and event groups (FreeRTOS), the Pico's `loop1()`, `Ticker`, `esp_timer`, `TimerOne` |
| Interrupts, registers | `when_pressed`, `add_event_detect` | `Pin.irq` | `attachInterrupt`, `gpio_isr_handler_add`, `ATOMIC_BLOCK`; an Uno's port registers (`PORTB` …) |
| Sleep, watchdogs | | `machine.deepsleep`, `lightsleep`, `RTC().memory`, `esp32.wake_on_ext0`, `WDT` | `esp_deep_sleep_start`, `esp_light_sleep_start`, `RTC_DATA_ATTR`, `esp_task_wdt.h`, `avr/wdt.h` |

They talk over the wires. A computer pulls the lines of its bus low and lets them go, bit by bit, a module answers in the
same way, and without a pull-up, with a wrong address, with crossed lines or at the wrong speed they do not understand each
other. A display shows what has reached its memory. The tab *Buses* lists who is there and what a computer has said and
heard, byte by byte, and the scope draws the edges themselves; when it shows too long a time for single bits, *Show the
bits* takes you to them.

![A weather station: a Pico reads a BME280 and writes on an OLED display, over the same two wires. The scope shows 200 µs of their clock and data, and the tab Buses says what was asked and answered](screenshot_buses.png)

**Keys, knobs and motors.** What hands do on a table, the mouse does on the sheet: hold a key of the keypad, drag an encoder's
knob round and press its middle, pull the stick of a joystick, which springs back, or hold the mouse on the motion sensor's
dome, and somebody walks past. The contacts bounce for a moment, as real ones do, and a program has to cope with that. A
stepper motor is a rotor between windings, and only their currents pull it from step to step. If the steps come too fast, the
load is too heavy, or the current goes off while the rotor still swings, it loses some. Its program does not notice; the panel
counts them.

![A machine's axis: an ESP32 sends steps, an A4988 divides each into eight and holds the current, and a NEMA 17 goes round once and back. The scope shows the current in one winding, which becomes a sine](screenshot_steps.png)

**Real software.** Usually the lab reads a program itself: that starts at once. Two switches above the program let the real
thing run instead:

* *Machine code*, for an Uno and a Nano. The simulated ATmega328P carries out the same instructions as a real one at 16 MHz,
  each in its number of clock cycles, with its timers, converter, serial port, I²C, SPI, interrupts, EEPROM, watchdog and
  sleep. The Arduino IDE's own compiler makes the code from your sketch, with every library that you have installed; the IDE
  has to be on your computer for that. A `.hex` file from elsewhere runs without it.
* *Real Python*, for a Raspberry Pi. The Python on your computer runs the program, with all the packages that you have
  there: NumPy, OpenCV, PyTorch. Its pins, buses, sensors and cameras are still those of the circuit, since `gpiozero`,
  `RPi.GPIO`, `smbus2`, `spidev`, `serial`, `picamera2` and the others are the lab's. Computing takes as much of the
  circuit's time as that Raspberry Pi would need, estimated from the speed of your processor, and there is no more memory
  than it has. Such a program has your rights on your computer, so one that came with a circuit waits until you press
  *Run it*. With a Wi-Fi router on the sheet, its connections stay in the lab's network; without one it uses your
  computer's own, like any other program.

A program can have several files, also in the lab's own Python and C++. They have tabs above it: modules and folders of
modules, headers and further `.ino` files, data. *+ File* adds one, and a whole folder can be dropped on the window. What a
program writes appears there as well, to be kept or saved.

**Linux.** A Raspberry Pi runs Linux, and in the lab it has one: a small Raspberry Pi OS of the lab's own, with the prompt
`pi@raspberrypi:~ $` in the console. Type there as at a real one: `ls -l`, `cat /proc/cpuinfo`, `pinctrl get 17`,
`i2cdetect -y 1`, `python3 main.py &`, `top`, `sudo reboot`. The shell reads what bash reads: pipes and redirection,
variables and arrays, `if`, `for`, `while`, `case` and functions, scripts, whose mistakes it tells with their line, jobs
with `&`, `fg`, Ctrl+C and Ctrl+Z, `trap`, aliases, and the arrow keys for the lines typed before. Besides the shell's own
words 189 commands are there, each where Raspberry Pi OS keeps it (`/usr/bin/ls`, `/usr/sbin/ifconfig`), and `help` lists
them: for files and text (`grep`, `sed`, `awk`, `find`, `sort` …), about the system (`ps`, `top`, `free`, `df`, `vcgencmd`,
`raspi-config nonint` …), for pins and buses (`pinctrl`, `gpioset`, `gpiomon`, `i2cget`, `i2cdump` …) and for the network
(`ip`, `ping`, `curl`, `wget`, `nc`, `nmcli` …). Several programs run at the same time. They share the computer's pins,
buses, files and network, and a pin belongs to one of them at a time. Services start with the computer: write a unit file
and enable it with `sudo systemctl enable`, add a line to `/etc/rc.local`, or hand a table to `crontab`; `journalctl`
shows what they have printed. `python3` alone gives Python's own prompt, and `pip list` names the libraries that are
there.

Usually the lab starts your program at once, as if you had typed `python3 main.py`. The shell comes when you type a line
that no program is waiting for, whether the program still runs or has ended. With *It starts with: The prompt* the
computer comes up as a real one does, and waits for you; the ready circuit *Raspberry Pi: Linux at the prompt* does so,
with a service, a line for cron and a shell script to try. It is not a real kernel, and it runs no program from elsewhere:
every command is the lab's own, written after the manual of the real one, and what the shell answers has been compared
with a real bash. A command that a real Raspberry Pi has and the lab's has not says so, in brackets; so does one that
needs what the lab cannot give: an editor for the whole screen, packages to install, another computer to log in to.
Nothing of all this reaches your computer or the real internet.

The system keeps count as a real one does. The processor's time is what a program has computed: `top` and `ps` show
100 % for a loop that never rests, and next to nothing for a program that sleeps or waits for an edge at a pin, a byte or
a connection. `time` and `time.process_time()` tell what a command has taken, and the load average rises and falls by the
kernel's own arithmetic, a look every five seconds that fades over one, five and fifteen minutes. All of that time counts
as the program's own (`user`); what a kernel would do for it is not told apart. Services are kept as systemd keeps them.
A program that fails is started again if its unit asks for it, and given up after five starts within ten seconds;
`systemctl --failed` lists what has failed, `systemctl status` says what a service ended with and how much of the
processor it has had, and `journalctl -p err` picks the lines that are errors, also a program's own that begin with `<3>`.
A circuit begins with its computers already on for a minute. `sudo reboot` starts one anew: its programs are ended, its
pins are let go, and it is back after its *Time to start*, with its files (but for those in `/tmp`), with its services
and the `@reboot` lines of cron, and with an uptime that counts from there.

![A Raspberry Pi 4 with Linux at its prompt. A service that systemd has started lets the first LED beat, which the scope shows. At the right the console: pinctrl switches the second LED on and reads three pins, and a shell script says every second how warm the processor is and whether the button is held](screenshot_linux.png)

**Memory cards.** A microSD card on its small board hangs on the SPI bus, and a program keeps its files there, with `SD.h`,
`sdcard` or `machine.SDCard`. Pick it, and the panel lists what is on it, folder by folder, while the program writes. Texts
open there and can be changed, pictures are shown, and *Keep* takes what a program has written into the circuit. Drop files
of yours on the card, or a whole folder, as if it were in your computer. A click takes it out of its slot and puts it in
again. What a program has written but not closed by then is lost, and the program has to start the card once more: try
whether yours does. Three kinds of boards carry it. The cheapest needs 5 V and never lets go of MISO, so nobody else can
answer on that bus. One is built with more care. And one is nothing but contacts: 5 V destroy its card.

![An Arduino Uno keeps a logbook on a memory card: every second a line with the time from a DS3231 and what a DHT22 measures. At the right the file, as it grows; the scope shows when the Uno speaks to the card](screenshot_card.png)

![Which tones are these? A Raspberry Pi 5 runs your computer's Python: it measures 512 voltages with an MCP3008, numpy.fft finds 440 Hz and 1 kHz in them, and an OLED shows the spectrum](screenshot_software.png)

**Remote controls.** A remote control lies beside the circuit, joined to nothing. Hold one of its keys with the mouse, and
its LED flickers some 38,000 times a second, in flashes whose lengths and pauses say which key that is. It is one of
six: the two small ones that come with sets of parts, and four of televisions, by Samsung, Sony and Philips, each with
another way of saying it. An infrared receiver (TSOP382, VS1838B) makes high and low of the flashes for a pin of a computer,
and `IRremote`, `IRremoteESP8266`, `ir_rx` or a Raspberry Pi's own system make the key of them again. The other way round
works too: an infrared LED at a pin, and a program that lets it flicker, is a remote control for every receiver of the
circuit. A receiver hears as a real one does: ten metres far in the dark and four in daylight, only light of its own
frequency, and none that never pauses, which it takes for a lamp. Hold the mouse on it, and a hand covers it.

![A lamp with a remote control: the mouse holds its key 2, the receiver makes high and low of the flashes, which the scope shows, and the Arduino Uno's IRremote reads the key from them and turns the lamp green](screenshot_remote.png)

**Computers that call each other.** On the two wires of I²C a board can also be the one that is called. An Arduino takes
an address with `Wire.begin(8)` and names two functions: one for what comes, one for the answer that somebody asks for.
While they run, its chip holds the clock line down, and whoever asks waits. A Pico and an ESP32 do it as sketches too,
each in its own way: a Pico is asked again whenever its queue is empty, and an ESP32 cannot hold the clock, so it sends
what lay ready, and its answers are one read behind. With MicroPython a Pico is a memory chip for the others
(`machine.I2CTarget` with `mem=`), or its program hears of every step of a call. A Raspberry Pi calls them with `smbus2`:
so an Arduino measures voltages for a computer that has no analogue inputs. Machine code does it by the registers of the
chip, from both sides. The tab *Buses* of a board lists whom it can call, at which address it is called itself, and what
came and went, byte by byte. And the lab says why nobody answers: another address, a program that has not taken one, a
board that sleeps, a message longer than the 32 bytes that an Arduino keeps.

![Two Arduinos on two wires: the Uno tells the Nano how bright its lamp shall be, and asks how often its button was pressed. The scope shows one such call, a message of one byte and an answer of two; at the right what came and what went, as the Nano's tab Buses lists it](screenshot_called.png)

**Cameras.** A camera hangs on its ribbon at a Raspberry Pi or an ESP32-CAM. What stands before it is your choice: a sheet
that you draw on with the mouse, a picture of yours (drop it on the window), a chart with known colours, or the double
pendulum of the same circuit. The program gets what a real camera would send: in the sizes and as many times a second as this
module can, with noise when there is little light, smeared and slanted where something moves fast, since each row is exposed at
its own time. The exposure needs some pictures to settle, and a Camera Module 3 has to find its focus. `picamera2` and
`esp_camera.h` take the pictures; OpenCV, Pillow and NumPy work on them. What a program shows with `cv2.imshow` opens as a
window over the sheet, with its sliders, and it gets the keys and the mouse.

![A Raspberry Pi 4 photographs the sheet, and a neural network reads the digit on it. The tab Network shows what its layers make of the picture; the scope shows the bus to the display](screenshot_camera.png)

**Neural networks.** Drop an `.onnx` or `.tflite` file on the window, and the computer that is picked has it among its files.
`onnxruntime`, `tflite_runtime`, `cv2.dnn` and TensorFlow Lite Micro run it there, with numbers of 32, 16 or 8 bits, and give
the results that the real ones give. A run takes the time that this board needs for it: a MobileNet 17 ms on the four cores
of a Raspberry Pi 5 and 0.2 s on a Zero 2 W. What is too large for a board's memory fails there as well. The tab *Network*
draws the network while it works: each layer with its weights and its share of the time, the numbers that come out of it, as
pictures where they are pictures, and the connections that matter at the moment. Point at a number to see where it comes
from. That works for the real `onnxruntime` of your computer too.

![The simulator's own agent, policy.onnx, on a Raspberry Pi 5: it reads two angle sensors over SPI and drives two motors through H bridges, and the double pendulum stands on its head after a second. At the right its layers at work: red numbers are positive, blue ones negative](screenshot_network.png)

**Wi-Fi.** Put a *Wi-Fi router* on the sheet, and the boards that have a radio can talk to each other. A Raspberry Pi joins
its network by itself, an ESP32 and a Pico W when their program gives the right name and password. Each gets an address, and
finds the others by their names. They call each other, serve web pages, send datagrams and messages over MQTT (the router is
the broker), and ask the router for the time. An ESP32 can open a network of its own as well, or talk from radio to radio
without any (ESP-NOW). How far away a board is, is one of its values: with the distance it becomes slower, and in the end it is
lost. The tab *Wi-Fi* lists who is there and what was said, and dots fly where something is said.

*Open its page in the browser* shows what a board serves in your own browser: its page with the buttons, its pictures, the film
of its camera. The address is one that only your computer has: `127.168.1.141` for the board `192.168.1.141`. There is no
internet behind the lab's router, and the programs that the lab runs itself never reach your real network.

![Three boards that know nothing of each other: a Pico W tells the router's broker how warm it is, a Raspberry Pi hears that and decides, an ESP32 shows it and switches the heater. At the right the router's panel: who is there, and what was said](screenshot_wifi.png)

**When it goes wrong.** Parts have limits: they get hot, burn out and break through. *Checked for mistakes* on the
panel says what is wrong and why (an LED without a resistor, a chip without a supply, a coil that is switched off
without a diode, two outputs joined, a short circuit, 5 V at a 3.3 V pin, a bus without pull-ups, SDA and SCL swapped,
nobody at the address that a program asks, a camera that is not plugged in, a program that listens at another speed than a
module speaks, a text display whose glass gets too little voltage or whose wires lead to other pins than the program says, a
memory card that no board can read or that the 3.3 V of a Nano cannot feed, a file that nobody closes, an infrared LED that
shines without flickering, a sketch that never calls `resume()` or whose `tone()` takes the timer of its receiver, a Wi-Fi
password that is not the router's, a call to a board that does not listen there, a board that is called and holds the clock
down for too long, two that answer at one address …), and many of its findings have a button that puts them right: it adds
the missing part and wires it. What has burnt out is a new part as soon as you change the circuit; a computer, a module or
a stepper motor stays burnt until you press *Put in a new one*.

**Keeping it.** `Ctrl`+`S` saves the circuit, its programs and their files as one text file (`.circuit`), and `Ctrl`+`C`
copies what is picked as text, to paste into another circuit or a message. *More* exports the circuit for SPICE (ngspice, LTspice) and the
scope's data as CSV. The last circuit is there again the next time; one that cannot be read is not lost, but kept as
`%APPDATA%\Double Pendulum\unreadable.circuit`.

| Input | Action |
|---|---|
| Drag a part from the shelf, or click it and then the sheet | Put it down; `A` or `/` looks for one by name |
| Drag from a pin; `W` | Draw a wire; let go in the open to go on from click to click |
| Drag a part or a wire | Move it; with `Shift`, pick several, or draw a frame around them |
| `R` / `X` | Turn / mirror what is picked or carried; the arrow keys nudge it |
| Click a value; `Shift` + wheel over a part | Type another / turn its main value (finer with `Ctrl`) |
| Click a switch or a memory card; hold a button or a key, also of a remote control; drag a knob or a stick | Work it |
| Wheel, drag with the right button, `F` | Zoom, move the sheet, show all of it |
| Right-click | What can be done with the part or the wire |
| `Delete` / `Ctrl`+`D` | Take away what is picked / the same once more |
| `Space` / `S` / `R` with nothing picked | Pause or resume / one small step / switch it on afresh, all cold and uncharged |
| `+` / `−`, `[` / `]` | Faster / slower time, less / more time on the scope |
| `C`, `D`, `V`, `M`, `U` | Voltage colours, dots, numbers, the magnetic field, American symbols |
| `F5`, `Ctrl`+`Enter` | Run the program of the computer picked |
| Drag on a camera's sheet | Draw what it sees, with the pens and the eraser below it |
| `Ctrl`+`O`, or drop files on the window | Open a circuit; a program (`.py`, `.ino`, `.hex`, or its folder), a neural network (`.onnx`, `.tflite`) or any other file for the computer under the mouse, or the one picked; files and folders for a memory card; a picture for a camera |

The other keys are the pendulum's, and `H` lists them all. What is simulated, and how it is checked, is in
[Circuits against the laws of electricity](#circuits-against-the-laws-of-electricity).

### Saving and sharing

The links on the *Presets* heading save and open set-ups and take pictures; each has a key too.

**Set-ups.** `Ctrl`+`S` saves the sliders, the integrator and its time step, and the moment shown (both angles and
angular velocities) as a few lines of text in a `.dpsetup` file, in *Documents\Double Pendulum* unless you choose
another folder:

```
Double Pendulum set-up
name = Moon swing
gravity = 1.62 m/s^2
arm 1 length = 1 m
...
angle 1 = 2.0943951023931957 rad (120.0 deg)
angular velocity 1 = 0 rad/s
```

Numbers are written with as many digits as they need to read back exactly, so whoever opens the file sees the very
same run unfold from that moment: the simulation is deterministic. (Opened in a second copy of the simulator, a
set-up copied 24 seconds into a chaotic prototype run gave angles and speeds identical, to the last digit shown,
to the first run's 25 seconds later.) `Ctrl`+`O`, a drop on the window or the command line opens one; the
set-up's name becomes the heading, and double-clicking a slider goes back to the set-up's value. `Ctrl`+`C` puts the
same set-up on the clipboard as one line (`Double Pendulum set-up: name = Moon swing; gravity = 1.62 m/s^2; ...`),
to paste in a message; `Ctrl`+`V` opens a set-up from the clipboard, even with other text around it. Lines can
be left out (they keep their current values; angles and speeds are 0), and values beyond a slider's range are kept
at its end, with a note saying so. The agent is not part of a set-up: opening one shows the free pendulum.

On the hardware bench the file also has the parts (with those of their values that were changed), the wires and the
program, and opening it opens the bench:

```
part = 1 pololu-37d-70 500 0
part = 5 vnh5019 250 0 amps=8
wire = 5 phase-a 1 phase
program = hold auto=1 model=1 protect=1 target1=90 target2=150 ...
```

**Data.** `Ctrl`+`E` (or the *CSV…* link) saves the run as a CSV file, for a spreadsheet, Python or MATLAB: a header
row, then a row every 10 ms of simulated time, from the start of the run (or the last 10 minutes of it) to the
moment shown, so a rewind exports the run up to where it was rewound to. The columns, in SI units with a full
stop for the decimals:

| Column | |
|---|---|
| `t_s` | time (s) |
| `theta1_rad`, `theta2_rad` | the arms' angles from straight down, counter-clockwise; not wrapped, so full turns count |
| `omega1_rad_s`, `omega2_rad_s` | their angular velocities |
| `x1_m`, `y1_m`, `x2_m`, `y2_m` | the balls' centres from the pivot (y up) |
| `speed1_m_s`, `speed2_m_s` | the balls' speeds |
| `kinetic_J`, `potential_J`, `mechanical_J` | the energies (potential is 0 with both arms hanging) |
| `lost_J`, `motor_work_J` | energy lost to friction and air drag, and put in by the motors, since the start |
| `torque1_Nm`, `torque2_Nm` | the motors' torques (agent mode, hardware bench) |

On the hardware bench there are nine more: `target1_rad` and `target2_rad` (where the program wants the arms),
`current1_A`, `current2_A`, `winding1_C`, `winding2_C` (the motors' currents and temperatures), `supply_V`, `supply_A`, and
`computer_load` (the share of its time the control loop takes).

The rows are kept as the run is computed, so they hold what was shown, parameter changes and drags included. To
read it in Python: `pandas.read_csv("Prototype 2026-12-22 15.48.csv")`. (A spreadsheet set to a decimal comma may
need to be told the file uses full stops.) Saving the set-up as well (`Ctrl`+`S`) records how the run began.

**Pictures.** `F12` saves the window, just as it shows (without tooltips or what the mouse is over), as a PNG in
*Pictures\Double Pendulum*, named by date and time, and copies it to the clipboard as well (as a bitmap, and as PNG
for the programs that take it). A short note at the top of the view says where it went.

**GIFs.** `Shift`+`F12` (or the *GIF* link) records the next 4 seconds of the 3D view, at 30 frames a second and
at most 720 pixels wide, as a GIF that loops. While it records, the link and the window's title count the seconds
(neither is in the recording), and pressing it again stops sooner. The GIF is written in the background, saved in
*Pictures\Double Pendulum* beside the pictures, and copied to the clipboard as a file, so pasting it in a chat or an
e-mail attaches it. Four seconds of the prototype swinging take about 360 KB: every frame shares one palette and
holds only what changed since the one before (the stand, the floor and the grid are written once). Recording costs
a little CPU while it lasts; the encoder is written into the simulator, so it needs nothing extra.

**Arrows.** `F` puts three arrows on each ball, explained by a legend under the set-up's name:

* **velocity** (blue, as the kinetic energy): as long as the way the ball goes in 0.1 s;
* **weight** (yellow, as the potential energy);
* **the arms' pull** (pink): the force the arms put on the ball, worked out from the equations of motion as the
  ball's mass times its acceleration, less its weight and the air's drag.

Forces are drawn per kilogram of ball, all to one scale, so the two balls compare directly: the weight arrow is
always g long (0.18 of the pendulum's reach), and weight and pull add up to the ball's acceleration (but for the
drag). With weightless rods and no motors, ball 2's pull lies exactly along its rod: it is the rod's tension
(pulling) or compression (pushing, when the pendulum stands upright). Heavy rods, bearing friction and above all
the motors add a sideways push, and in agent mode that is how the policy's torques move the balls. Ball 1's pull
is that of both arms: rod 1 holds it, and arm 2 hangs from its axle. When the pendulum hangs still, both pulls are
exactly as long as the weights, and opposite. The arrows stay while paused and follow a rewind; they are hidden
while a ball is dragged, as the mouse moves it then. An arrow longer than 1.2 times the pendulum's reach is cut to
that length.

**Motion blur and ghosts.** While the run plays, the arms are blurred as a camera would see them: see-through copies
of the moving arms are spread over the last 60th of a second (of simulated time), fading with age, so a fast ball
leaves a short comet and a fast rod sweeps a fan, while the leading edge stays sharp. There are as many copies as keep
them 1.5 pixels apart, up to 48, and none for an arm that moves less than 2 pixels; a paused frame is sharp. `G`
shows **ghosts** instead of, or as well as, the blur: six copies of both arms as they were 0.05 to 0.3 s ago, like a
stroboscope photograph, so the way the lower arm whips past the upper one shows in a single frame. They stay while
paused, and follow a rewind. Both come from the trail's samples (both angles every 5 ms of simulated time). The
copies are lit evenly and cast no shadows; they write depth, so where copies overlap only the front one shows, and
all copies of one shape are drawn together in one instanced draw.

**Sliders:** gravity (0.5–25 m/s², Earth marked), both arm lengths (0.1–2 m), ball masses (0.01–5 kg), rod
masses (0 = weightless, up to 2 kg), bearing friction, air density (0 = vacuum, sea level marked), time scale and
integration time step.

### Theme and text size

`L`, or *Light* on the panel's subtitle, switches to a **light theme** (and *Dark* back): a white panel and
charts, a light grey 3D view, the title bar to match, and the arm and energy colours a shade darker to stand out
on white. At first the simulator follows the Windows setting for apps (*Settings → Personalization → Colors*).

`Ctrl`+`=` and `Ctrl`+`-` (or *A+* and *A−*) make the **text** larger or smaller, from 80% to 150% in tenths,
and `Ctrl`+`0` sets it back to 100%. Everything drawn in the window's own units grows with it: the panel, the
charts, the labels and buttons over the 3D view, the help; the 3D scene keeps its full resolution. The window
must keep room for the layout (960 × 620 at that size), so a small window allows less than a large or maximized
one; the notice says when. When the panel no longer fits the window's height, the wheel scrolls it (a thin bar
at its right edge shows where), while over a slider's track the wheel still nudges the value.

Both are kept between runs.

### Undo

`Ctrl`+`Z` undoes a change and `Ctrl`+`Y` (or `Ctrl`+`Shift`+`Z`) does it again, up to 200 changes back; a notice
says what was undone. What counts as a change is what is changed on purpose:

- a slider, as one step for a whole drag, for wheel turns or `+` / `-` presses less than 1.5 s apart, or for a typed
  value or a double-click back to the preset's value; and the integrator. Undoing one sets the value back and the
  run goes on from where it is;
- a preset, an opened or pasted set-up, a start from the map of chaos, a throw of a ball, or a restart (`R`).
  Undoing one of these brings back the run as it was: the set-up, the moment, and for the latest six of them its
  time, trail, charts and rewind as well (a few MB each; older ones start again from the moment kept);
- on the [hardware bench](#hardware-bench), which has a list of its own: a part added, moved, swapped or taken away, a
  wire, a value, the program, the ring dragged, or a rig opened;
- in the [circuit lab](#circuit-lab), which has its own list too: whatever changes the sheet, a program or a setting.

The view (camera, trail, arrows and the rest), pausing and agent mode are not changes to undo; undoing a preset
chosen in agent mode brings back the free pendulum.

### Settings kept between runs

When the window closes (or Windows shuts down) the simulator writes a few lines to
`%APPDATA%\Double Pendulum\settings.ini` and reads them at the next start, so it opens as it was left:

- the window's place and size, and whether it was maximized (a place no screen covers any more is ignored);
- trail, motion blur, ghosts and arrows, focus mode, the Path / Poincaré choice and the folded panel sections;
- the theme and the text size;
- the set-up last used, **from its start**: a preset by its number, or else all of it, as on the clipboard
  (`Ctrl`+`C`), with the time scale. A run left in agent mode keeps the set-up from before it;
- the hardware bench as it was left, and whether it was open;
- the circuit lab's view, and whether it was open; its circuit is beside this file, as `last.circuit`.

A `.dpsetup` file or a policy named on the command line still starts the run instead; a circuit opens in the lab, in front
of the last set-up. The file is plain text: delete it to start as new, and a line it cannot read is skipped.

### Rewind

The program keeps the last minute of the run: a snapshot of the whole simulation every 1/60 s of simulated time
(its state, parameters, time step, integrator and motor torques, and the agent's state), about 3 900 of them in
1.5 MB. Drag along the energy chart and the pendulum, both plots and the trail show the run at the time under the
mouse; a line marks that moment and the curves after it are dimmed. Held past either end of the chart, the mouse
scrolls it back through the minute (or forward again). Let go and the run goes on from there if it was running
(`Space` starts it if it was paused): it replays what the pendulum did, a throw, a flip or the agent's swing-up, and
carries on live when it gets back to the present. The badge counts down to that moment. `←` steps back a frame
and `→` forward, `Shift` a second at a time, and `End` jumps back to the present.

The replay is exact, not an approximation: the simulation is deterministic, so running on from a snapshot gives
bit for bit the same motion. To show a moment between two snapshots, the program runs on from the one before
it. A test build compares each snapshot a replay reaches with what the replay computed: 260 of 260 agreed to
the last bit for the free pendulum, and 239 of 239 through the agent's swing-up, the policy's decisions and the
LQR's catch. After an 80-second run, which had already dropped its first 14 seconds, a replay of the whole stored
66.28 seconds reached 3 903 snapshots, and all 3 903 agreed. What was changed during the run (a slider, the
integrator, the agent switched off) is in the snapshots, so it is replayed too, and the sliders show the values of
the moment shown. Changing something while the past is shown drops the recorded future, and the run goes on live
from there with the change. A restart, a preset, a throw, agent mode or `C` starts a new recording.

### Presets

| Key | Preset | What it shows |
|---|---|---|
| 1 | Prototype | The `sim1.cpp` set-up: 1 kg steel balls on 1 m weightless rods, no friction, no air, from 90°/90° |
| 2 | Lab rig | A tabletop rig: 40 cm and 35 cm aluminium arms (≈12 mm rods), 150 g and 100 g steel balls, ball bearings, still air. It slowly loses energy, as a real one does |
| 3 | Bars | Two solid aluminium bars, the "chaotic pendulum" seen in science museums |
| 4 | Inverted | Balanced upside down, nudged by 0.1°: chaos amplifies the tiny difference |
| 5 | Normal mode | A small swing in the slow normal mode (θ₂ = √2 θ₁): regular, periodic motion |
| 6 | Whip | A heavy upper arm drives a light lower arm, which whips around |

## The physics

### Model

Two rigid arms swing in parallel vertical planes, as on real double pendulums, so they can pass each other. Arm 1
hangs from a fixed bearing; arm 2 hangs from a bearing at the end of arm 1. Each arm is a uniform **aluminium rod**
(2700 kg/m³) with a solid **steel ball** (7850 kg/m³) fixed at its end. The sizes follow from the masses and real
densities: a 1 kg steel ball is 62 mm across, and a 120 g, 40 cm aluminium rod is 12 mm thick. Each arm is
therefore a compound pendulum, with its real centre of mass and moment of inertia:

```
per arm:  m = m_rod + m_ball
          S = m_rod·L/2 + m_ball·L                                    (first moment about its pivot)
          J = m_rod·(L²/3 + r_rod²/4) + m_ball·(L² + 2/5·r_ball²)      (moment of inertia about its pivot)
```

The angles θ₁ and θ₂ are measured from the downward vertical. With d = θ₁ − θ₂, Lagrange's equations give:

```
[ J1 + m2·L1²     L1·S2·cos d ] [θ1'']   [ −L1·S2·sin d·ω2² − (S1 + m2·L1)·g·sin θ1 ]   [Q1]
[ L1·S2·cos d     J2          ] [θ2''] = [ +L1·S2·sin d·ω1² −  S2·g·sin θ2           ] + [Q2]
```

With weightless rods and point-like balls this reduces exactly to the prototype's equations. The test suite checks
this on 200 000 random states.

### Real-world losses (Q₁, Q₂)

* **Bearing friction:** viscous, with torque −b × the bearing's relative angular velocity. The pivot sees ω₁,
  and the joint sees ω₂ − ω₁ (equal and opposite on the two arms).
* **Air drag on the balls:** F = −½ ρ C<sub>d</sub> A |v| v. C<sub>d</sub> = 0.47 (a smooth sphere), and A is
  the ball's real cross-section.
* **Air drag on the rods:** the same quadratic law applied along the length of each rod to the velocity component
  normal to the rod (cross-flow, C<sub>d</sub> = 1.2). For rod 1 this has a closed form. For rod 2, whose points
  move with both arms, the integral is evaluated with 8-point Gauss–Legendre quadrature.

The power removed by these forces is integrated together with the motion. So *kinetic + potential + dissipated*
must stay constant, and any change in it is numerical error. The panel shows that error live, as the
**energy-balance error**.

### Motors (agent mode)

A motor in the pivot (the *shoulder*) turns arm 1 against the mount with torque τ₁, and a motor in the joint (the
*elbow*) turns arm 2 against arm 1 with torque τ₂, counter-clockwise positive like the angles. The elbow motor
pushes back on arm 1, so the motors enter Lagrange's equations as **Q₁ += τ₁ − τ₂** and **Q₂ += τ₂**. Their work,
τ₁·Δθ₁ + τ₂·Δ(θ₂ − θ₁) per step, is exact because the torques are constant during a step. It is counted, so
*kinetic + potential + dissipated − motor work* stays constant and the energy-balance check keeps working with
the motors on.

### Numerics

* **4th-order Runge–Kutta** with a fixed 0.5 ms step (2000 steps per simulated second), adjustable from 0.05 to 20 ms.
* A fixed-step accumulator decouples the physics from the frame rate. 1 simulated second takes 1 real second at
  ×1.00, at any frame rate.
* The prototype's **semi-implicit (Euler–Cromer)** method and plain **explicit Euler** are included for comparison
  (`I` key). Their energy errors are visible straight away.
* If the motion blows up (e.g. explicit Euler with a large step), the run stops at the last good state and says so.
  Press `Space` to restart.
* The normal-mode periods come from the linearised equations: det(K − ω²M) = 0.

## Validation

`physics_tests.exe` checks the engine against independent physics. These are the latest results:

| Check | Result |
|---|---|
| Point-mass limit = the prototype's equations (200 000 random states) | max relative difference 3·10⁻¹⁴ |
| Equations satisfy Lagrange's equations (rods, balls, friction, drag; finite differences) | residual 7·10⁻⁸ |
| Slow normal mode period vs theory, T = 2π/√((2−√2)g/L) | 2.6210526 s vs 2.6210524 s |
| Fast normal mode period vs theory, T = 2π/√((2+√2)g/L) | 1.0856775 s vs 1.0856755 s |
| 90° swing of a compound pendulum vs the exact elliptic-integral period | 2.0682814 s, relative error 6·10⁻¹³ (the small-angle formula would say 1.7523 s) |
| Energy conservation, 60 s of chaotic motion, RK4 at 0.5 ms | relative error 9·10⁻¹¹ (prototype set-up), 2·10⁻⁹ (compound bars) |
| The same with the prototype's Euler–Cromer at 1 ms | 17 % and 37 % |
| Time reversibility: 3 s forward, then 3 s backward through chaos | back to the start within 2·10⁻¹³ rad |
| Friction and drag only ever remove energy (lab rig, 60 s) | never rose; 89 % dissipated; balance error 6·10⁻¹⁰ |
| Motors: holding torques at 1000 random angles; 30 s of random torques with friction and drag | arms stay still (acceleration below 2·10⁻¹⁴ rad/s²); balance error with the motor work 3·10⁻¹⁰ |
| Measured convergence order | RK4: 4.01, Euler–Cromer: 1.00 |

It also reports the chaos: two runs of the prototype that start 10⁻⁹ rad apart differ by 0.1 rad after 24 s.
That's why the long-term motion of a real double pendulum cannot be predicted, even though the simulation of a
given start is accurate.

### How close to real pendulums?

`reality_check.exe` compares the **default settings** (1 kg balls on weightless 1 m rods, no air, no friction) with
real pendulums of different sizes, running the simulator's own engine. It takes 5 to 25 seconds. In short: the motion
is right, but by default the pendulum loses no energy, and real ones do.

Against measured pendulums:

| Measured | Pendulum | Real | Default | Air slider at sea level |
|---|---|---|---|---|
| Period of a small swing | 0.99 m, the seconds pendulum | 2.0000 s | 2.0002 s | |
| | 0.17 + 0.23 m double pendulum | 1.1006 s | 1.1028 s | |
| Speed lost in a minute | 0.5 m, balls of 12, 24 and 36 mm | 44, 34 and 29 % | none | 5, 11 and 12 % |
| Swings until 1/8 of the width is lost, released at 1.9°, 7.6° and 30° | 3.2 m, wooden ball of 17.5 cm | 121, 36 and 10 | never | 239, 60 and 15 |
| | 3.2 m, lead ball of 5 cm | 193, 90 and 30 | never | 1292, 323 and 79 |
| Energy left after 30 s | 0.17 + 0.23 m double pendulum | 31 % | 100 % | |
| Time until an arm is 10° off its recorded motion (median of 84 starts) | the same | | 2.8 s | |

The equations hold: with sizes and losses fitted to two of the double pendulum's four recordings, they follow the
other two for 10.8 s. With the fitted sizes but no losses it is 2.5 s, so the losses are what is missing. The friction
slider alone gets 3.9 s at best, because it puts the same friction on both bearings; friction in the pivot alone would
get 4.9 s.

At other sizes, the program compares the default with a *real build* of it: aluminium rods 4.9 mm thick (in proportion in
the scaled copies), good ball bearings and sea-level air. This is a calculation, not a measurement: the engine's
equations plus what the default leaves out. The default always keeps 100 % of its energy.

| Arms | 1 kg balls: real build's energy after a minute | default within 10° of it for | Scaled copies: real build's energy after a minute | default within 10° of it for |
|---|---|---|---|---|
| 0.1 m | 87 % | 5.0 s (6.0 swings) | 19 % (1 g balls) | 1.1 s (1.3 swings) |
| 0.2 m | 85 % | 4.2 s (3.6 swings) | 34 % (8 g balls) | 1.5 s (1.3 swings) |
| 0.5 m | 76 % | 4.7 s (2.5 swings) | 50 % (125 g balls) | 2.6 s (1.4 swings) |
| 1 m, the default | 61 % | 3.7 s (1.4 swings) | 61 % (1 kg balls) | 3.7 s (1.4 swings) |
| 2 m | 37 % | 3.1 s (0.8 swings) | 70 % (8 kg balls) | 5.3 s (1.4 swings) |

* **What matters most** at 1 m is the air (acting on the balls alone it leaves 75 % of the energy after a minute, on the
  rods alone 81 %) and the rods' weight (a 0.3 % shorter period). Each takes the default 10° off within 7 s. Bearing
  friction, the equator's weaker gravity or a release 0.1° off take 10 to 14 s, and the integration's own error 33 s.
* **To get closer**, give the rods their weight and switch the air on. With 50 g rods and air at 1.225 kg/m³, the
  simulator stays within 10° of the real build for 10.4 s, as long as if the pendulum were released 0.1° off, and has
  65 % of its energy after a minute.
* **How sure this is.** The real build's drag coefficient for the balls, 0.64, fits all 26 of Newton's counts with a
  typical error of 6 %. The simulator's 0.47, which is for a steady stream, gives 15 % at best. The bearings are assumed
  to be good ones (friction coefficient 0.0015); others can lose much more, as the recorded double pendulum suggests. That
  is the only double pendulum among the measurements; the others are single pendulums.

Sources: the double pendulum is [Kaheman et al. 2022](https://arxiv.org/abs/2205.06231)
([data](https://github.com/dynamicslab/MultiArm-Pendulum)); 0.5 m is
[Lee and Ju 2020](https://arxiv.org/abs/2002.03796); 0.99 m is
[Kater's pendulum](https://en.wikipedia.org/wiki/Kater%27s_pendulum); 3.2 m is Newton's *Principia*, Book II,
Section VI, General Scholium ([1729 translation](https://en.wikisource.org/wiki/The_Mathematical_Principles_of_Natural_Philosophy_%281729%29/Book_2/Section_6)); the bearings' coefficient is
[Koyo's](https://koyo.jtekt.co.jp/en/support/bearing-knowledge/8-4000.html).

### Balls on perfectly smooth asphalt

`drop_test.exe` drops balls of different elastic force, the force with which a squashed ball pushes back, on perfectly
smooth asphalt, and compares their bounces with measured ones. It takes about a second. In the simulator, `D` shows these
drops ([Ball drop](#ball-drop)). The pendulum's balls hang on rods and never touch anything, so the bounce is a model of
its own (`ball_drop.hpp`); the fall uses the engine's gravity, air density, drag coefficient and RK4. In short: a ball's
losses decide how high it comes back, not its stiffness, unless it is hard enough to dent the asphalt.

The same ball with a different elastic force, a basketball pumped up and dropped 2.05 m (measured on a level floor,
whose material the paper does not give):

| Pressure | 0 psi | 1 | 2 | 4 | 6 | 8 | 11 | 13 |
|---|---|---|---|---|---|---|---|---|
| Elastic force 1 cm deep | 199 N | 252 N | 304 N | 409 N | 514 N | 618 N | 776 N | 880 N |
| Real rebound | 34 cm | 69 cm | 93 cm | 117 cm | 126 cm | 139 cm | 150 cm | 155 cm |
| Calculated rebound | 35 cm | 68 cm | 89 cm | 115 cm | 130 cm | 140 cm | 150 cm | 154 cm |

Eight balls dropped 1 m on the smooth asphalt (calculated):

| Ball | Elastic force 1 mm deep | Peak force | Squash | Contact | Rebound | Bounces over 1 mm |
|---|---|---|---|---|---|---|
| Squash ball, cold | 6 N | 55 N | 8.5 mm | 4.2 ms | 12 cm | 2 |
| Tennis ball | 7 N | 164 N | 8.4 mm | 5.0 ms | 61 cm | 16 |
| Superball, worn | 18 N | 190 N | 4.8 mm | 2.8 ms | 55 cm | 10 |
| Basketball, 8 psi | 62 N | 850 N | 13.7 mm | 9.1 ms | 71 cm | 19 |
| Football, 0.80 bar | 73 N | 784 N | 10.7 mm | 7.3 ms | 76 cm | 27 |
| Baseball | 159 N | 1016 N | 3.5 mm | 1.7 ms | 23 cm | 4 |
| Golf ball | 662 N | 903 N | 1.2 mm | 0.8 ms | 75 cm | 24 |
| Steel ball, 25.4 mm | 6538 N | 2922 N | 0.4 mm | 0.2 ms | 9 cm | 4 |

* **Stiffness.** A ball of a golf ball's size, weight and losses comes back to 74 to 75 cm whether it is as soft as rubber
  (0.001 GPa) or as stiff as soft plastic (1 GPa), although the stiff one hits 15 times harder and touches the asphalt
  for a sixteenth of the time. From about 2 GPa on it dents the asphalt, which keeps the energy: 65 cm for hard plastic,
  29 cm for brick, 11 cm for steel.
* **The force against measurements**, on hard plates: given the measured contact time, the peak force is 13 % off
  typically and 20 % at worst for five balls, and 7 % for a tennis ball from 1.4 to 14 m/s. For a football, with nothing
  fitted to it, it is 7 % off. The five balls are squashed 5 to 33 % too deep.
* **What is fitted.** The basketball's rebounds are fitted with two constants for its wall, taking the floor as rigid.
  With the same wall, a football dropped 2 m comes back to 146 cm (FIFA's top class: 135 to 155 cm). A tennis ball with
  its measured return speeds, dropped 2.54 m, comes back to 136 cm (the rules: 135 to 147 cm). The pressure at which
  asphalt dents, 164 MPa, is fitted to the steel ball's rebound from real asphalt, so that rebound is no test.
* **Real asphalt** sends a golf ball back to 61 to 65 cm from 1 m (54 to 68 cm is usual), not 75. Probably that is because
  it is rough: the 61 cm are from porous asphalt, whose surface is coarser. No measurements on perfectly smooth asphalt
  were found.
* **The simulator's defaults.** The air, off by default for the pendulum, takes up to 4 cm off these rebounds (it is
  counted here and in the ball drop). The 0.5 ms steps are fine for the fall but too long for the bounce of a hard
  ball, so the contact takes 215 to 465 steps of its own.

Sources: five balls [Cross 1999](https://web.archive.org/web/2020id_/http://www.physics.usyd.edu.au/~cross/PUBLICATIONS/BallBounce.pdf);
the tennis ball and its rule [Cross 1999](https://web.archive.org/web/2016id_/http://www.physics.usyd.edu.au/~cross/PUBLICATIONS/7.%20BallsDynamicTests.PDF);
the golf ball's losses [Cross 2010](https://doi.org/10.1119/1.3488187); the football
[Mills et al. 2022](https://doi.org/10.1007/s12283-022-00389-y) and
[FIFA](https://digitalhub.fifa.com/m/4e93a32cd03542cf/original/testing-manual-fifa-quality-programme-for-footballs-2018.pdf);
the basketball [Allen and Allen 2022](https://arxiv.org/abs/2202.03034); the squash ball
[WSF](https://www.klubben.no/media/multicase/documents/wsf_ball-specifications.pdf); asphalt's stiffness
[Gudmarsson et al. 2012](https://vpp.sbuf.se/Public/Documents/ProjectDocuments/2c09d4e2-94cf-4cfe-a5cb-1d61e9dfd2a0/FinalReport/SBUF%2012803%20Slutrapport%20Doktorsavhandling%20Resonance%20Testing%20of%20Asphalt%20Concrete.pdf);
real asphalt [Tokyo Metropolitan Government](https://www.kensetsu.metro.tokyo.lg.jp/documents/d/kensetsu/2021006) and
[Higuchi et al. 2010](http://library.jsce.or.jp/jsce/open/00035/2010/65-05/65-05-0038.pdf).

### Hardware against its data sheets

The [hardware bench](#hardware-bench) runs on `hw/`, which takes two steps of 0.125 ms for each 0.25 ms step of the
pendulum:

* **Motors:** the winding's resistance and inductance, a torque in step with the current, a back-EMF in step with the
  speed, the rotor's inertia, friction, and what the gears lose. The constants follow from the data sheet's stall torque
  and current and its no-load speed and current. The winding heats up with the current and its resistance with it; 40 °C
  above the temperature it stands, it burns out.
* **Gears:** play, teeth that give a little, and the rotor's inertia times the square of the ratio.
* **Stepper motors:** a magnetic field that pulls the rotor along in microsteps, weaker the faster it turns, until the
  load is too much and the rotor slips by four full steps.
* **Drivers:** resistance and voltage drop, current limits, and a chip that switches off when it gets too hot.
  **Supplies:** a battery sags and runs down, a mains supply gives no more than its largest current.
* **Computers:** a round of the control loop takes the time to read the sensors over their bus, do the sums at what they
  cost that processor and tell the drivers, and its results count only after that. Its PWM has steps. Under Linux a round
  starts a little late now and then, and when its supply breaks down, the computer starts up again.
* **Sensors:** steps, noise, a steady error round the turn, and lag. The program knows the joints only by them.

`hardware_tests.exe` checks this in about 5 seconds. These are the latest results:

| Check | Result |
|---|---|
| Stalled, the motors give the data sheet's torque at the data sheet's current (16 motors and servos) | within 0.07 % |
| Turning, they keep to the straight line from stall to no-load speed | half the torque at half the speed; no-load speed within 3.2 % |
| Energy: what the motors take is work, heat, friction and gear losses | 0.00 % unaccounted for |
| Friction holds an arm up to its limit and not beyond; no torque within the gears' play | holds at 80 %, falls at 130 % |
| A stepper motor under 80 % of its torque holds, and under 115 % it loses steps | 1.2° behind its field; four full steps at a time |
| Hobby servos against their data sheets' time for 60° | 0.12 s (0.10), 0.21 s (0.14) and 0.19 s (0.14): slower, as they have to start and stop |
| A stalled motor's winding settles where its heat flows off as fast as it comes | 63.6 °C, as the closed form gives |
| The control loop asked for 1000 rounds a second | 587 on an Arduino Uno, 1000 on a Teensy 4.1 |
| Two motors swing both arms up and balance them, at 100, 40 and 20 % strength | up after 0.9, 1.4 and 3.1 s |
| One motor on the shoulder does the same | up after 2.5, 2.5 and 5.4 s |
| Both, from random starts | 16 of 16 |
| Any motor or servo, on either joint, becomes a rig that runs when the missing parts are added | 38 of 38 |
| Faults (18 kinds) are found, and their button clears them | 18 of 18 |
| The same bench runs the same way each time, also from a copy | to the last bit |

**How sure this is.** The numbers a maker publishes are matched; the motion as a whole has not been compared with a real
arm. What makers leave out is set to what is typical of a part of that size: the small gearmotors' and servos' rotor
inertia, inductance and cooling, some of the play, and what a sum costs each computer. Cogging, magnetic saturation, iron
losses, wear and the ripple of the PWM are left out. Every number can be changed on the bench.

Sources: Pololu's [37D](https://www.pololu.com/category/271/37d-metal-gearmotors) and
[25D](https://www.pololu.com/category/115/25d-metal-gearmotors) gearmotors; maxon's
[RE 30](https://www.maxongroup.com/maxon/view/product/310007) with its
[gears](https://www.maxongroup.com/maxon/view/product/166163),
[EC 45 flat](https://www.maxongroup.com/maxon/view/product/397172) and
[ESCON 50/5](https://www.maxongroup.com/maxon/view/product/409510); ROBOTIS's
[XM430-W350](https://emanual.robotis.com/docs/en/dxl/x/xm430-w350/),
[XM540-W270](https://emanual.robotis.com/docs/en/dxl/x/xm540-w270/),
[XL430-W250](https://emanual.robotis.com/docs/en/dxl/x/xl430-w250/) and
[AX-12A](https://emanual.robotis.com/docs/en/dxl/ax/ax-12a/); Waveshare's
[ST3215](https://www.waveshare.com/st3215-servo.htm); CubeMars's
[AK60-6](https://www.cubemars.com/goods-1142-AK60-6+V11.html) and
[AK80-9](https://www.cubemars.com/goods-982-AK80-9.html); TowerPro's
[MG996R](https://people.ece.cornell.edu/land/courses/ece4760/FinalProjects/f2017/kmv48_rp625/kmv48_rp625/kmv48_rp625/MG996RTowerPro.pdf);
the [L298N](https://www.ece.nus.edu.sg/ee3032/html/Common/L298datasheet.pdf),
[TB6612FNG](https://toshiba.semicon-storage.com/info/docget.jsp?did=10660),
[TB6600](https://www.makerguides.com/wp-content/uploads/2019/10/TB6600HG-Datasheet.pdf) and
[moteus](https://mjbots.github.io/moteus/reference/hardware) drivers; the
[AS5600](https://look.ams-osram.com/m/3ac60b27c91075b5/original/AS5600_FS000133_2-00.pdf) encoder.

### Circuits against the laws of electricity

The [circuit lab](#circuit-lab) runs on `circuit/`:

* **The equations** are Kirchhoff's: the currents into every net add up to zero, and so do the voltages round every
  loop. The unknowns are the voltages of the nets and whatever else the parts have inside: a coil's current, the
  voltage across a junction, a motor's speed, a filament's temperature. They are solved together, with Newton's method,
  since diodes and transistors are not straight lines.
* **In time** they are solved with an implicit method of second order (TR-BDF2) that keeps every charge. It measures its
  error at every step and sets the length of the next one by it, between a 400th of the time that the scope shows and a
  picosecond, and a step ends exactly where something switches. Only what is over within a 400,000th of that time, or
  sooner, is jumped over. What goes on as abruptly after a switch has turned, such as the voltage at an LED whose 100 mA
  a transistor lets go of, is taken with the simplest rule, step by step: the other one would swing far past its goal
  there. How many such steps a kind of jump needs, the engine remembers from the last time.
* **The parts** follow their own laws, with what real ones add to them: Shockley's equation, and the charge stored in a
  junction, for diodes; the models of Gummel and Poon for bipolar transistors and of Enz, Krummenacher and Vittoz for
  MOSFETs; series resistance and leakage for capacitors; a core that fills up and its losses for coils; two travelling
  waves for a cable; back-EMF and inertia for motors. Chips are described by what their pins do, with the limits in
  their data sheets.
* **Heat.** What a part takes and does not store or pass on warms it, and its values move with its temperature. Above
  what it stands, it burns out.
* **RGB LEDs.** Each of the three crystals has a junction, a contact that gives way as the current grows, and a thin wire,
  fitted to the curves in a maker's data sheet. They warm each other through the housing, and each burns out by itself. What
  colour they give together follows from their wavelengths, how bright each of them is, and how the eye weighs each
  wavelength (CIE 1931). The sheet shows it as nearly as a screen can. An eye goes on seeing for a moment what has gone: so
  the pulses of a computer merge into steady light, unless you slow time down to look at them.
* **Text displays.** Their chip (HD44780) has its memory for 80 letters, 192 letters of its own and eight that a program
  draws. It needs its time for every byte: what comes too early is lost. Since it gives the rows of dots their turns, a dot
  that is off gets some voltage as well. How dark a dot becomes follows from the mean square of its voltage, which the knob
  at V0 sets: with too little nothing is to be seen, with too much all of the dots are. In the cold the glass needs more
  of it and becomes slow.
* **Memory cards.** The controller in a card gets its commands over the wires, byte by byte, as a real one does. It wants
  74 clocks before the first one, has to be woken, gives and takes blocks of 512 bytes, and is busy for some milliseconds
  with each block that it has got, now and then for much longer. The files lie in these blocks as on a card from a PC, in
  FAT16 or FAT32, with their folders and long names. The Uno's library asks for the same blocks as the real one, in the same
  order. So everything takes its real time; and if the card comes out, or its supply fails in the middle of a block, what it
  holds afterwards follows from the blocks that had got there.
* **Remote controls.** Light goes from every infrared LED and every remote control to every receiver, weaker with the
  square of the distance. An LED's light follows its current from step to step, so it makes no difference what lets it
  flicker: a library, a program's own loop, a timer. The receiver is a photodiode, a filter that lets its one frequency
  through, a gain that follows the signal, and a counter: some periods in a row have to come before its output goes
  down, and some have to be missing before it goes up again. So it hears what the data sheet of a TSOP382 says: other
  frequencies less well, weak light in the dark but not in the sun, and a beam without pauses only for a moment. A
  library looks at the pin as the real one does, an Uno's every 50 µs by its timer 2, and tries one language after the
  other on what it has measured. So what a real sketch loses is lost here as well: a message that comes before the last
  one was fetched, and all of them once `tone()` has taken that timer. A Raspberry Pi's system gives a program each key as
  Linux does: when the next message begins or 125 ms of darkness have passed, and as held down from half a second on.
* **Linux.** Every program of a Raspberry Pi is a machine of its own, with its own clock, and whichever is furthest behind
  goes on first, 20 µs at a time: so what several of them do to the pins happens in the right order. Around them a small
  system keeps what a kernel keeps: the processes with their numbers, parents and groups, the pipes and files between them,
  who may read from the terminal, signals, and a journal. The shell and its commands are programs too, written in the
  lab's Python; `systemd` is one of them, which reads the unit files, starts the services, and starts one again that has
  failed if its unit says so. All of them see one tree of files, and those under `/proc`, `/sys` and `/dev` say
  what the circuit is doing at that moment: how warm the processor is, what each pin does and who has taken it, which
  chips answer on a bus, the addresses in the network. A pin that one program has taken is busy for the others, as with
  the kernel's driver. On a bus one conversation ends before another program's begins, and a signal that would cut one in
  two waits until it is over. A program that is stopped with Ctrl+Z stands still with its pins as they are. The computer's
  clock begins on 1 January 2026 at noon and goes with the circuit's time. The processor's time of a program is what its
  threads' clocks go on while they carry out instructions; what they sleep does not count, nor an instruction that has
  to wait and is tried again, for an edge, a byte or an answer. `ps`, `top`, `time` and a service's `CPU:` line read that
  count, and the load is taken from it every five seconds with the kernel's own three factors (1884, 2014 and 2037 of
  2048). A computer that restarts itself keeps the moment at which it went down, and its uptime counts from there.
* **Computers that are called.** A board with an address has a piece of hardware for I²C that works byte by byte, as the
  one in an ATmega328P does: it acknowledges its address, tells the program of every byte, and holds the clock line down
  until the program has dealt with it. Whoever calls works the two wires edge by edge then, and reads them. So a clock
  that is held, a byte that is refused and a pin for 3.3 V on wires that are lifted to 5 V are what the wires do, and not
  what a library was told. Above that each library has its manners: the 32 bytes that an Arduino's `Wire` keeps and its
  deafness after a longer message, a Pico's question whenever its queue is empty, the answer of an ESP32 that lay ready
  before the call, the events of MicroPython. A chip that sleeps lightly does not hear its address, and one in a deep
  sleep has none.
* **Stepper motors.** A winding has its resistance, its inductance and the voltage that the turning rotor makes in it, and
  its current pulls the rotor by the sine of the angle between them, which goes round 50 times in a turn of a NEMA 17. The
  rotor has its inertia, some friction and, in a 28BYJ-48, a gear. Steps, holding torque, resonance and lost steps follow from
  that alone. An A4988 switches its current on and off some 30,000 times a second; computed is what that comes to on average.
* **The mini-computers'** programs are translated into simple instructions, and each takes its time, so a pin changes
  at the moment its line is reached. A pin has the resistance of its transistors, a pull-up, a threshold with a
  hysteresis and two protection diodes, and the USB cable, the regulator and the rails with their capacitors are
  simulated too. Numbers are as large and as exact as on the real board: 16 bits for an Uno's `int`, 32 for its decimals
  and for MicroPython's.
* **Tasks and interrupts.** An ESP32's tasks (FreeRTOS) share its two cores: on each of them the most urgent one that has
  something to do goes on, equals take turns of a millisecond, and an interrupt takes its time from them. A task that keeps
  the first core busy for five seconds makes the watchdog start the board again. An Uno's interrupt comes 3 µs after the
  edge and holds up `loop()` for as long as it takes.
* **Sleep.** A board in a deep sleep has given up its program. Its pins let go, unless they are held, an ESP32 DevKit takes
  9 mA instead of 60, and a time or a pin starts it again, with what was marked to stay in its memory. After a supply that
  was too weak for a moment, a watchdog or a restart the program can ask for the reason, as on the real board.
* **Machine code.** The ATmega328P is there with its registers, its 2 KB of memory and all of its instructions but the one
  that writes to its own program. The parts beside the processor count its clock cycles and act at the pins by the bits of
  their registers. While a program waits in a loop or sleeps, the time is passed over in one go, up to the next thing that
  happens.
* **Real Python** runs as a process of its own, and the two take turns: the circuit does not go on before it knows what
  the program did up to that moment, and the program gets the voltages of just that moment. Its time is what its
  thread has computed, times how much slower the Raspberry Pi is.
* **Neural networks** are computed by the simulator itself, layer by layer, as ONNX and TensorFlow Lite define them, with the
  rounding of their 8-bit ones. The time that a run takes on the board follows from its multiplications and from published
  measurements of such boards, with one core or with several.
* **Cameras.** The pictures reach the program at the moments at which a real camera would have them; the billions of bits a
  second on the ribbon are not simulated. How bright a dot is follows from the light, the lens, the exposure and the size of
  the dot, its noise from the number of electrons in it, and the exposure is found the way libcamera does it.
* **Wi-Fi.** What is sent arrives after the time that it needs. The radio and the software of a board take about a millisecond,
  and an ESP32 gets 10 Mbit/s through, a Pico W 5, a Raspberry Pi 4 100. How strong a signal is follows from the distance:
  −34 dBm at 3 m, and 9 dB less each time that doubles. A weak one is slower, and parts of it get lost and are sent again;
  at 250 m nothing can be made out any more. An ESP32 that saves power hears only ten times a second unless it has just
  talked. A stream of bytes arrives whole and in order, and waits when the other one does not fetch it; calls are refused or
  time out, with the errors that Linux and the small boards have for that. What the radio takes comes out of the supply. The
  packets are not calculated bit by bit, and `https` is not encrypted: it is only answered as if it were.
* **The double pendulum** on the sheet is the simulator's own (see [The physics](#the-physics)), here with motors that have a
  winding: the arm's speed makes a voltage in it, and its current the torque.
* **What they say to modules and displays** goes over the wires as voltages. The ports of a computer pull their pins low and
  high at the times that their own clocks give, and a module follows the edges as its data sheet says: it knows its
  registers and commands, answers with the resistance of its own transistors, and measures what is there, so that a
  converter reads the voltage at its input and a power meter the current through it. A library is a program of its own above
  that. Its texts are written for the simulator, with the names and the behaviour of the real one. Millions of edges a
  second would be slow, so once a bus has shown over the wires that everybody on it understands every byte, long
  conversations on I²C, SPI, light strips and the wires of text displays are handed over whole, in exactly the time that
  they take over the wires. Every change of the circuit, and every second, is a reason to prove it anew, and a scope that
  looks closely sees every bit. *Buses: Edge by edge* in the values of a computer computes them all.

`circuit_tests.exe` checks this in about a minute and a half; named parts run on their own (`circuit_tests.exe diodes noise`).
These are the latest results:

| Law | What is checked | Result |
|---|---|---|
| Ohm, Kirchhoff | a cube and an endless ladder of resistors | 833.3333 Ω (5/6 of 1 kΩ) and 1.6180350 Ω (the golden ratio, 1.6180340) |
| Kirchhoff | 165 circuits put together at random: 75 of common parts, 60 of every kind of part, 30 with computers whose programs switch and read random pins | none got stuck; the currents at every net add up to zero within 3 µA, and what all parts take within 0.6 µW, for each ampere and watt where there are more |
| Conservation of energy | the 338 parts of the 73 ready circuits that take or store energy | what each takes is its heat and work or is in its field, within 0.5 %; the whole circuit within 0.02 % |
| Q = CU, U = L dI/dt | a capacitor charges; a coil, a capacitor and a resistor ring down | within 0.0003 V of 5 V; 25.01 µJ given = 12.52 µJ of heat + 12.51 µJ in the fields |
| Faraday's induction | a transformer 10 : 1; a coil with 49 mJ in its field is cut off | 10.0000 : 1, and 8 Ω behind it look like 799.9 Ω; the coil makes a spark at 8 kV, or 11.9 V with a diode |
| Biot and Savart | the field in the middle of a square of wire, 10 cm wide, at 1 A | 11.3137 µT (exact: 11.3137) |
| Neumann's integral, Nagaoka's table | two coils in the air; a coil from its shape | within 2·10⁻¹⁴ of the integral; within 0.004 % of the table |
| Skin effect | 2 mm of copper at 1 MHz | 42.9 mΩ/m instead of 5.5 |
| Heaviside's telegraph equations | a pulse in a 50 Ω cable | arrives after 50.54 ns; the echo from an open, a short-circuited and a 150 Ω end makes 1 V into 2.000, 0.000 and 1.500 V; a quarter of a wave turns 100 Ω into 25.000 Ω; sloped edges of 2 to 13 ns arrive with their corners, within 6 mV of 5 V |
| Gauss | two plates | 88.542 pF, as ε₀A/d; a spark at 3 kV/mm |
| Shockley | a diode behind a resistor; transistors; LEDs in seven colours from −40 to 85 °C | 4.351061 mA (exact: 4.351061), −2.06 mV/K; 59.2 mV for ten times the current; the voltages of the LEDs fall as in Kingbright's sheets, within 0.03 mV/K |
| Changes while it runs | eight kinds of semiconductor, resistors and fuses in a circuit without a ground: each value to both its ends, each model, and back; and what has burnt | 718 changes: 15 mV at most from a circuit that began with the new values; 28 times what burnt is new as soon as something else is changed |
| Transistors | a differential pair, an amplifier, a MOSFET | within 0.0007 of tanh; gain 40.6 (g·R: 40.7); the square law within 0.00 %, 59.8 mV per tenfold below the threshold |
| Johnson and Nyquist | the noise of a resistor beside a capacitor | 4.06 nV/√Hz for 1 kΩ, as √(4kTR); 2.029 µV in all, as √(kT/C) |
| Frequency response | an RC filter; a resonant circuit from 100 Hz to 10 MHz | 0.707106 and −45.0000° at the corner; within 0.0003 of R/(R + jωL + 1/jωC) |
| RGB LED | the curves from 1 to 29 mA and the temperature coefficients in Kingbright's sheets; three currents and one leg for all; sweep, frequency response and noise against the slope of its curve; 2000 mixes of its light against the spectra of its crystals; pulses for 10, 50 and 100 % of the time, and how much they flicker; the same colour from five libraries | 9 mV (red), 35 mV (green) and 23 mV (blue) off at most, −2.00, −3.00 and −3.00 mV/K from −40 to 85 °C; the common leg carries the sum; 10⁻⁷ dB and 0.001 %; within 0.0002 of the eye's numbers; 10, 50 and 100 % of the light; 100 pulses a second look steady within 1.6 %; 94 examples from the documentation of `colorzero` give what it says there |
| Text display with 16 pins | its chip, its glass and its light against the data sheets of their makers; voltages and currents at its pins; random programs over its wires in the long and in the short way; 21 programs with five libraries on six boards; 31 mistakes, some of them in the cold and in the heat | 42 facts about its instructions, places and times, and its 192 letters dot by dot; a dot that is on shows 8.7 times as much as one that is off, and takes 168 ms, at 0 °C 668 ms; 2.2 V are high and 0.6 V low; both ways end with the same letters, the same memory and the same levels read back; each mistake is found, and 12 of them are mended by a click |
| Motors | speed, starting current, run-up, load | 9600 rpm, 1.47 A, 28 ms, 5628 rpm at 3 mN·m, as in the formulas |
| Stepper motors | a 28BYJ-48 with its ULN2003 board, a NEMA 17 with an A4988: their steps, their currents, how fast they start and what they can carry | 510 steps of the small one turn its shaft by 90.09° (2038 for a turn, as its gear says); it keeps up or loses steps at 10 of 10 rates and loads as its data sheet has them; the A4988's currents keep to its table within 1.8 mA at 258 places; the NEMA 17 swings about a step at 196 Hz, and a mass at such a spring at 198; what the supply gives is heat and moving mass within 0.24 % |
| Heat | a lamp, a fuse, a resistor | the cold filament takes 14 times its current; a 1 A fuse melts after 26.6 ms at 3 A; 2.5 W burn a ¼ W resistor in 1.9 s |
| Programs | Python, MicroPython, Arduino's C++ | 78 programs, five of them of several files, print 3466 lines as the real thing does: CPython 3.11 with its libraries, g++, and for an Uno and MicroPython the rules of the C++ standard and of the makers' sources; of 17 programs with a mistake, each is told with its line, also after `with` and `finally` |
| Machine code | every instruction of the ATmega328P that calculates, with every operand; the others with their cycles; timers, converter, ports, interrupts, EEPROM, watchdog and sleep in a circuit | 5,177,344 results and their flags as the instruction set's manual says; 52 pieces of code to the cycle; 23 things as in the data sheet; of 3,000 damaged files of a compiler none does harm |
| Programs outside the lab | the talk between the lab and a program that runs by itself | computing, sleeping and waiting take the time they should, with two threads too; of 240 damaged messages none does harm |
| Linux | what a Raspberry Pi's programs ask of it; 28 sessions at the prompt of a Raspberry Pi 4, a 5 and a Zero 2 W, typed as a user types them, with pauses, Ctrl+C, Ctrl+Z and Ctrl+D: the shell's language, the commands, jobs and signals, services that run, fail and are given up, cron and `reboot`, the processor's time and the load with programs that compute, sleep and wait, pins and buses with real chips on them, the network with a server, the ready circuit; the terminal's screen; seven of the sessions in a real bash as well | a DS18B20 under `/sys/bus/w1/devices`, `vcgencmd`, `hostname`, `top`, `shutdown` …; 552 command lines answer with the 3,687 lines that are recorded for them, to the letter, but for 105 lines that say where a number may differ (a temperature, a process's number, a share of the processor); of 254 command lines that a real bash 5.3 was given too, 203 answer alike to the letter, 33 differ by the computer (Windows under it, another date, a newer bash, commands that it lacks), 8 by what the lab leaves out, and 10 need a terminal; each of 99 faults planted in the shell and the system is noticed, among them the one that made the lab crash after a `reboot` |
| Buses | I²C, SPI, serial ports, light strips, 1-Wire and a DHT22's wire, read back from the voltages on the wires alone | every byte, mark, parity bit and check sum is right, and the times keep to the makers' data sheets; an edge on an I²C line rises as its R and C say, within 1.1 % |
| Modules and displays | 23 of them, each at a Raspberry Pi, at a Pico and at an Uno, with programs like those that people write | what they measure and show is what the program reads and says, and every dot of every display is right; what the data sheets say in passing holds too, such as commands that are lost, or that a servo's pulse is never cut short |
| Memory cards | the controller of three generations of cards; 40 cards on which 10,000 things are done at random, read by a second program that knows nothing of the first; 300 cards that come out while they are written; 11 programs with five libraries on three boards, and machine code; cards that are pulled out, lose their supply, or are changed in the lab while a program writes | every block and every file is right, and whoever closes his files loses none of them; on the short way over the bus and edge by edge the same is read, wired rightly or in 45 wrong ways; 26 kinds of mistakes are found, and 10 of them mended by a click |
| Remote controls | 8,792 messages in 22 languages, said in flashes and read from them again; the receiver at six frequencies, in the dark, in a room, by day and in the sun; an LED that flickers rightly, too slowly, without a pause, or from too far; `IRremote`, `TinyIRReceiver`, `IRremoteESP8266`, `ir_rx`, `ir_tx` and the Raspberry Pi's system with six remote controls, and machine code that uses interrupts and two timers of the chip; a transistor that switches an LED's 100 mA 38,000 times a second; changes while a message is on its way | none is misread, keys that stay down go on as their makers say, and 56 keys have the codes that guides list for them; the receiver answers after 8 periods, as its data sheet says, reaches 10 m in the dark and 2 m in the sun, and ignores what does not flicker as it expects; every key arrives in the program with its address and command, and what an LED sends is heard again; nothing rises above the supply; 15 kinds of mistakes are found |
| Keys, knobs, sticks | a keypad, an encoder, a joystick and a motion sensor, read by ten libraries on a Raspberry Pi, a Pico, an ESP32 and an Uno | every key and every click, the right way round: 92 clicks through 2008 changes of the bouncing contacts; 12 kinds of mistakes with them and with stepper motors are found |
| What breaks | each kind of computer with 5 V at its 3.3 V pin or 9 V at its 5 V pin, a driver with too much voltage or none at its VDD, a Nano that is held in reset | it is destroyed or stands still (but an Uno and a Nano bear 5 V at their 3.3 V pin), and the rest of the circuit goes on as quickly as before: in 534 steps for 10 ms at most |
| Conversations in one go | 37 programs, whose conversations are also computed edge by edge | the same results in the same time (within 0.001 %), with 91 thousand steps instead of 4.4 million |
| A change in the middle of a conversation | eight modules at three boards, and machine code: values of parts are changed while the program talks to them, 480 times | nothing gets lost, comes twice or is read wrongly |
| Wi-Fi | who gets into a network; calls to a closed door, to nobody, to a name that nobody has; 300,000 bytes there and back; web servers in C++, MicroPython and Flask, WebSockets, MQTT, ESP-NOW, an ESP32's own network, the time | with the right name and password, and not too far away, and only so; the errors of Linux, MicroPython and the ESP32's libraries; every byte, in order, in 0.4 s; boards of different kinds understand each other in all of them; 13 kinds of mistakes in a network are found |
| Two computers | a Pico asks an ESP32 over a serial line, and a Raspberry Pi with 3.3 V an Uno with 5 V | 40 questions, 40 right answers; at another speed, or with a parity bit too many, it breaks as it should |
| Computers that call each other | Arduinos, a Pico and an ESP32 that have an address, called by each other and by a Raspberry Pi, in sketches, MicroPython and machine code; messages of 5 to 34 bytes, whole and in pieces; functions that take 7 µs and 5 ms; a board that sleeps, gives its address up, or gets another program in the middle of a call | each side prints what the real libraries give: an Arduino keeps 32 bytes and is deaf after a longer message, a Pico is asked again when its queue is empty, an ESP32 answers one read behind; whoever reads waits while the clock is held, 312 µs or 5.3 ms; in 18 calls between two chips every status is the data sheet's; `machine.I2CTarget` gives the events and the memory of MicroPython's own tests; 11 kinds of mistakes are found, among them why nobody answers |
| Faults | a line comes off, a short circuit, nobody at the address, a sensor unplugged | the errors that the real libraries give, and afterwards it works again |
| Neural networks | 308 operators in many forms, 11 networks from PyTorch and 8 with 8 bits, with what ONNX's own tests ask for or onnxruntime answers; TensorFlow Lite and TensorFlow Lite Micro | 327 of 327 right; the network that reads digits gives onnxruntime's answer to 80 of 80 pictures that it has never seen; a run takes as long as on the board, whatever this computer needs, and a pin that another thread switches blinks evenly beside it |
| Damaged files | 3000 networks and 6000 pictures with changed or missing bytes, and networks changed in ways that make no sense | each is refused in words, or it works; none does harm |
| NumPy, Pillow, OpenCV | programs whose every line was printed by the real ones | 468, 208 and 1,412 lines as there: numbers, shapes, pictures dot by dot, messages for mistakes |
| Cameras | sizes, times, exposure, colours and focus; a digit on the sheet; the pendulum seen through a Raspberry Pi's camera by OpenCV | the angle found in the pictures is that of the arm, within 0.4° on average and 1.1° at worst |
| Double pendulum | its energy, an arm held by a motor, three computers that read its angles; `policy.onnx` on a Raspberry Pi 5 | energy within 0.01 %; 2 V hold the arm at 29.79° (by hand: 29.79°); it stands on its head after about 1 s and stays there |
| Libraries | 124 for sketches, 64 of MicroPython, 191 of Python | none minds another one, whichever comes first |
| What the boards do themselves | an Uno's port registers, eleven ways to dim, tasks, timers, interrupts that come at the same moment, second cores, restarts and watchdogs, `rand()`, the converters' ranges | registers change their pins at the same moment, as the data sheet says; frequencies and duties within 0.04 %; everything else at its time and with its numbers |
| An ESP32's tasks | two cores, priorities, locks, queues, event groups, notifications, timers, interrupts over wires, on an Uno too | two sums on two cores take half the time; what is added without a lock gets lost, with one it does not; a task wakes within 60 µs of an edge; who never pauses is started again after 5 s |
| Sleep | deep and light, ended by a time, a button or one of two pins; a supply that fails; a slower processor | a DevKit takes 59 mA at 240 MHz, 30 mA at 80 MHz and 9 mA asleep; reasons, clock and lasting memory are right, and a held pin keeps its 3.3 V |
| Size | 1000 transistors at one supply; programs that ask for ever more memory, depth or time | each transistor within 7·10⁻⁹ V of one alone; 53 of 53 programs end with a message, and the simulator goes on |
| Ready circuits | 112 values in 45 circuits; the six with Wi-Fi, while their buttons are pressed, their knobs turned and their pages asked; 49 values in the six with keys, knobs and motors, 30 in the three with an RGB LED and 13 in the three with a bare text display, worked as their texts say; a logbook, three pictures and a web site on memory cards; a lamp, a thermometer and a menu that remote controls work; two Arduinos, a Raspberry Pi with an Arduino and an ESP32 with a Pico that call each other | as the textbook formulas give them, within the tolerance of each; and what stands on the displays, read from their pictures, is what there is to measure |

The parts are also measured the way their makers do it and compared with the data sheets: 268 numbers of 57 parts. All
of them keep the sheets' limits, and where a sheet gives a typical value, this is how near they come to it:

| Parts | What is measured | Farthest from a typical value |
|---|---|---|
| 12 diodes | forward voltage, leakage, capacitance, recovery time, Zener voltage and resistance | 1 % |
| 9 bipolar transistors | gain from 10 µA to 3 A, saturation, base voltage, breakdown of the base in reverse, transit frequency, capacitance | 5 % |
| 7 MOSFETs | on-resistance, threshold, transconductance, capacitances | 26 % (the 2N7000's on-resistance at 4.5 V) |
| 12 op-amps, comparators, timers and logic families | bandwidth, slew rate, own current, how far the output gets, delays, thresholds | 25 % (the NE555's low output, 75 mV instead of 100) |
| 10 regulators, motor drivers, a relay | output, dropout, own current, limits, voltage lost, when the relay pulls and lets go | 7 % |
| 7 mini-computers | what a pin gives under load, pull-ups, thresholds | 7 % |

(`circuit_tests.exe makers` lists all the numbers.)

**How sure this is.** The laws hold as exactly as the tables say, and the parts are as their data sheets describe a
typical one. No circuit has been compared with a real one on a table, though, and these things are left out:

* A chip's inside: an op-amp or a regulator follows from a few numbers, not from its transistors.
* What wires do to each other: a net has 0.1 pF to ground, and a wire has a resistance only if *Wires have a
  resistance* is ticked. `M` shows the field around them, but it does not act back on the circuit. For that there are
  parts: coils, coupled coils, plates, long wires and cables.
* Of the computers, everything but their pins, converters, PWM, buses, timers, cameras and Wi-Fi: Bluetooth, sound, video, a
  Raspberry Pi's graphics processor, an ESP32's touch pins and its second, tiny processor. Of Wi-Fi, walls and whatever else disturbs a radio. A Raspberry Pi's I²C, SPI and serial port are switched on (on a real one `raspi-config` does it), and
  its program is never held up by the rest of Linux. A computer is ready at once, unless you give it its time to start.
* Of the languages that the lab reads itself, what is used seldom: its Python has no integers beyond 64 bits, its C++ no
  templates made for one type only (`template <>`), no members of single bits and no classes that extend a library's. What is missing is told with its line, and machine code and real Python know all of it. How long a program takes is known to the
  cycle only for machine code; for the others it is an estimate, from measurements that others have published. Nor does a
  sketch that the lab reads itself run out of an Uno's 2 KB of memory. In machine code it does, just as on the table: the
  IDE's own example `SD/NonBlockingWrite` never gets as far as writing on an Uno.
* Of the large libraries, the rarer corners: Pillow's pictures with a palette, OpenCV's QR codes, face cascades, optical flow
  and video files (all its typefaces are drawn as one), onnxruntime's sequences and 4-bit numbers, LSTMs in `.tflite` files.
  Networks run but do not learn there. With real Python, your computer's own `numpy`, `cv2` and `onnxruntime` are used if it
  has them.
* How long a network takes is an estimate from a few measurements. Real runs differ from each other by a factor of two as
  well, by the library, its version and the cooling.
* The camera's lens draws without errors, and its light comes from a lamp whose colour does not change. The pendulum's motors
  have no inertia of their own, and no data sheet of the AS5048A could be read: it does what the libraries for it expect.
* Of the ATmega328P, what hardly any sketch uses: being asked over SPI by another chip, a crystal of its own for timer 2,
  and a program that writes to the program memory. The boards with other processors run no machine code.
* Of Linux, the kernel itself, and what a learner's Raspberry Pi seldom needs. There is one terminal, and it shows lines, not
  a whole screen: no editors; `less` and `more` print and do not page; `top` and `watch` end with `q` and Enter. Nothing
  can be installed: 51 commands such as `apt`, `nano`, `git` and `ssh` only say why they cannot run here, and 169 more of a
  real system (`tar`, `gcc`, `perl` …) say that the lab has not got them. Of bash, arrays with names for their places
  (`declare -A`) and patterns such as `!(*.txt)` are missing, and a function is shown as it was typed. A command inside a
  pipeline is no process of its own, so `ps aux | grep x` does not show the `grep`. `curl` and `wget` speak HTTP only.
  Files have no links, and nobody can be added to `pi` and `root`. Every program has a processor of its own, so none waits
  for another, and how long a command takes is an estimate. At most 48 programs run at once.
* Of computers that are called over I²C: addresses of ten bits, two that begin to call at the same moment, and the
  hardware of a Pico and of an ESP32 themselves, below their libraries. `machine.I2CTarget` is there on a Pico only. An
  interpreted sketch holds the clock some microseconds longer than the compiled one, and `delay()` inside a function
  that the library calls waits its full time, where a real Uno comes back early. Two boards talk edge by edge, with some
  20 steps for every bit: a circuit in which they never pause runs slower than real time.
* Of the modules, what hardly anybody uses: the scrolling commands of the OLED, the alarms of the clock, the comparator of
  the ADS1115, the motion processor inside the MPU-6050, the European letters that some text displays have instead of the
  Japanese ones.
* Of memory cards, FAT12 and exFAT, which the libraries here do not know, and the bus with four data wires to an
  ESP32-CAM's own slot: what is on that card is simply there.
* Of remote controls, the direction: only the distance between a light and a receiver counts, and no wall throws light
  back. The long messages of air conditioners are not among the 22 languages. How long a receiver listens to a beam
  without pauses, and how quickly its gain comes back, its data sheet does not say: those are estimates. An LED that a
  program lets flicker is followed change by change, 76,000 of them a second, so a message of a fifteenth of a second takes
  about a second to compute; what a remote control sends takes no such time.
* Size has an end: a sheet holds 3,000 parts and a circuit 50,000 unknown voltages and currents (those of 1,100
  Raspberry Pis), and what a program holds 192 MB. What asks for more is refused in words.
* Some numbers are typical ones for a part of that kind, as no data sheet was at hand or it does not say: the LEDs, the
  small motors, the inertia and the inductance of the 28BYJ-48, how long a key bounces, what a capacitor loses by
  itself, some of the Pico board's details, how steeply the dots of a text display darken with the voltage, how much
  current burns its light out, and how strong an ESP32's pins are (someone's measurement). Nearly every number can be
  changed.

Sources: Vishay's [1N4148](https://www.vishay.com/docs/81857/1n4148.pdf), [1N4007](https://www.vishay.com/docs/88503/1n4001.pdf),
[1N5408](https://www.vishay.com/docs/88516/1n5400.pdf), [UF4007](https://www.vishay.com/docs/88755/uf4001.pdf),
[1N5819](https://www.vishay.com/docs/88525/1n5817.pdf), [BAT85](https://www.vishay.com/docs/85513/bat85s.pdf),
[BZX55](https://www.vishay.com/docs/85604/bzx55.pdf) and [1N47xxA](https://www.vishay.com/docs/85816/1n4728a.pdf); onsemi's
[2N3906](https://www.onsemi.com/pdf/datasheet/2n3906-d.pdf), [2N2222A](https://www.onsemi.com/pdf/datasheet/pzt2222a-d.pdf),
[BC547B](https://www.onsemi.com/pdf/datasheet/bc546-d.pdf), [BC557B](https://www.onsemi.com/pdf/datasheet/bc556b-d.pdf),
[BD139](https://www.onsemi.com/pdf/datasheet/bd135-d.pdf), [BD140](https://www.onsemi.com/pdf/datasheet/bd136-d.pdf),
[TIP31C and TIP32C](https://www.onsemi.com/pdf/datasheet/tip31a-d.pdf) and
[2N7000](https://www.onsemi.com/pdf/datasheet/nds7002a-d.pdf); the
[2N3904](https://staff.washington.edu/kd1uj/BEE332/Lab1/NationalInstruments2N3904Datasheet.pdf); Infineon's
[IRLZ44N](https://www.infineon.com/dgdl/irlz44npbf.pdf?fileId=5546d462533600a40153567217c32725),
[IRF540N](https://www.infineon.com/dgdl/irf540npbf.pdf?fileId=5546d462533600a4015355e396cb199f) and
[IRF9540N](https://www.infineon.com/dgdl/irf9540npbf.pdf?fileId=5546d462533600a40153561132ac1dde); Alpha & Omega's [AO3400A](https://www.aosmd.com/pdfs/datasheet/AO3400A.pdf) and
[AO3401A](https://www.aosmd.com/pdfs/datasheet/AO3401A.pdf); the [BS250](https://www.diodes.com/assets/Datasheets/BS250P.pdf);
Texas Instruments' [LM358](https://www.ti.com/lit/ds/symlink/lm358.pdf), [TL072](https://www.ti.com/lit/ds/symlink/tl072.pdf),
[NE5532](https://www.ti.com/lit/ds/symlink/ne5532.pdf), [LM741](https://www.ti.com/lit/ds/symlink/lm741.pdf),
[LM393](https://www.ti.com/lit/ds/symlink/lm393.pdf), [NE555](https://www.ti.com/lit/ds/symlink/ne555.pdf),
[TLC555](https://www.ti.com/lit/ds/symlink/tlc555.pdf), [78xx](https://www.ti.com/lit/ds/symlink/lm340.pdf),
[LM317](https://www.ti.com/lit/ds/symlink/lm317.pdf), [LP2950](https://www.ti.com/lit/ds/symlink/lp2950-n.pdf),
[LM1117](https://www.ti.com/lit/ds/symlink/lm1117.pdf) (for the AMS1117), [DRV8833](https://www.ti.com/lit/ds/symlink/drv8833.pdf),
[L293D](https://www.ti.com/lit/ds/symlink/l293d.pdf), [74HC04](https://www.ti.com/lit/ds/symlink/sn74hc04.pdf),
[74HC14](https://www.ti.com/lit/ds/symlink/sn74hc14.pdf), [74LVC](https://www.ti.com/lit/ds/symlink/sn74lvc1g04.pdf) and
[CD4011B](https://www.ti.com/lit/ds/symlink/cd4011b.pdf); Microchip's
[MCP6002](https://ww1.microchip.com/downloads/en/DeviceDoc/MCP6001-1R-1U-2-4-1-MHz-Low-Power-Op-Amp-DS20001733L.pdf),
[MCP3008](https://ww1.microchip.com/downloads/aemDocuments/documents/MSLD/ProductDocuments/DataSheets/MCP3004-MCP3008-Data-Sheet-DS20001295.pdf)
and [ATmega328P](https://ww1.microchip.com/downloads/en/DeviceDoc/Atmel-7810-Automotive-Microcontrollers-ATmega328P_Datasheet.pdf);
the [L298](https://www.st.com/resource/en/datasheet/l298.pdf), the
[TB6612FNG](https://cdn.sparkfun.com/datasheets/Robotics/TB6612FNG.pdf), the
[SRD relay](https://www.circuitbasics.com/wp-content/uploads/2015/11/SRD-05VDC-SL-C-Datasheet.pdf), the
[SG90](https://www.friendlywire.com/projects/ne555-servo-safe/SG90-datasheet.pdf) and
[MG996R](https://www.electronicoscaldas.com/datasheet/MG996R_Tower-Pro.pdf) servos;
[Raspberry Pi hardware](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html), the
[RP2040](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf), the
[Arduino Uno](https://docs.arduino.cc/hardware/uno-rev3/) and the
[ESP32](https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf), its pins as
[measured in its forum](https://esp32.com/viewtopic.php?p=148584), and the
[ESP32-CAM](https://components101.com/modules/esp32-cam-camera-module)
([its pins](https://randomnerdtutorials.com/esp32-cam-ai-thinker-pinout/)).

The modules: NXP's [I²C specification](https://www.nxp.com/docs/en/user-guide/UM10204.pdf) and
[PCA9685](https://www.nxp.com/docs/en/data-sheet/PCA9685.pdf); Texas Instruments'
[ADS1115](https://www.ti.com/lit/ds/symlink/ads1115.pdf), [INA219](https://www.ti.com/lit/ds/symlink/ina219.pdf) and
[PCF8574](https://www.ti.com/lit/ds/symlink/pcf8574.pdf); Microchip's
[MCP4725](https://ww1.microchip.com/downloads/en/DeviceDoc/22039d.pdf) and
[AT24C256](https://ww1.microchip.com/downloads/en/DeviceDoc/doc0670.pdf); InvenSense's
[MPU-6050](https://cdn.sparkfun.com/datasheets/Sensors/Accelerometers/RM-MPU-6000A.pdf), ROHM's
[BH1750](https://www.elechouse.com/elechouse/images/product/Digital%20light%20Sensor/bh1750fvi-e.pdf), u-blox's
[NEO-6](https://content.u-blox.com/sites/default/files/products/documents/NEO-6_DataSheet_%28GPS.G6-HW-09005%29.pdf), the
[DHT22](https://cdn-shop.adafruit.com/datasheets/Digital+humidity+and+temperature+sensor+AM2302.pdf), the
[WS2812B](https://cdn-shop.adafruit.com/datasheets/WS2812B.pdf), and of the displays the
[SSD1306](https://cdn-shop.adafruit.com/datasheets/SSD1306.pdf),
[ST7735R](https://cdn-shop.adafruit.com/datasheets/ST7735R_V0.2.pdf),
[HD44780U](https://cdn.sparkfun.com/assets/9/5/f/7/b/HD44780.pdf) and
[TM1637](https://m5stack.oss-cn-shenzhen.aliyuncs.com/resource/docs/datasheet/unit/digi_clock/TM1637.pdf). No data sheet
could be read of the BME280, the DS3231, the MAX7219, the DS18B20 and the DHT11: these do what the libraries for them
expect ([Adafruit_BME280](https://github.com/adafruit/Adafruit_BME280_Library/blob/master/Adafruit_BME280.cpp) with Bosch's
formulas, [RTClib](https://github.com/adafruit/RTClib/blob/master/src/RTClib.h),
[MD_MAX72XX](https://github.com/MajicDesigns/MD_MAX72XX/blob/main/src/MD_MAX72xx.h),
[OneWire](https://github.com/PaulStoffregen/OneWire/blob/master/OneWire.cpp),
[DallasTemperature](https://github.com/milesburton/Arduino-Temperature-Control-Library/blob/master/DallasTemperature.h) and
[DHT](https://github.com/adafruit/DHT-sensor-library/blob/master/DHT.cpp)).

The libraries of the programs are written anew, with the names and the behaviour of the real ones, after these sources:
[Wire](https://github.com/arduino/ArduinoCore-avr/blob/master/libraries/Wire/src/Wire.cpp),
[MicroPython's I²C](https://github.com/micropython/micropython/blob/master/ports/rp2/machine_i2c.c) and
[ssd1306](https://github.com/micropython/micropython-lib/blob/master/micropython/drivers/display/ssd1306/ssd1306.py),
[smbus2](https://github.com/kplindegaard/smbus2/blob/master/smbus2/smbus2.py),
[spidev](https://github.com/doceme/py-spidev/blob/master/spidev_module.c),
[pyserial](https://github.com/pyserial/pyserial/blob/master/serial/serialposix.py),
[pynmea2](https://github.com/Knio/pynmea2/blob/master/pynmea2/nmea.py),
[RPLCD](https://github.com/dbrgn/RPLCD/blob/master/RPLCD/lcd.py),
[bme280](https://github.com/robert-hh/BME280/blob/master/bme280_float.py),
[TinyGPS++](https://github.com/mikalhart/TinyGPSPlus/blob/master/src/TinyGPS++.h),
[Adafruit_NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel/blob/master/Adafruit_NeoPixel.h),
[Adafruit_ST7735](https://github.com/adafruit/Adafruit-ST7735-Library/blob/master/Adafruit_ST7735.cpp),
[Adafruit_INA219](https://github.com/adafruit/Adafruit_INA219/blob/master/Adafruit_INA219.cpp),
[Adafruit_MPU6050](https://github.com/adafruit/Adafruit_MPU6050/blob/master/Adafruit_MPU6050.cpp), and the serial ports of the
[ESP32](https://github.com/espressif/arduino-esp32/blob/master/cores/esp32/HardwareSerial.h) and the
[Pico](https://github.com/earlephilhower/arduino-pico/blob/master/cores/rp2040/SerialUART.cpp).

RGB LEDs: Kingbright's [WP154A4SUREQBFZGC](https://static.chipdip.ru/lib/188/DOC011188118.pdf) and
[WP154A4SEJ3VBDZGW/CA](https://www.kingbrightusa.com/images/catalog/SPEC/WP154A4SEJ3VBDZGW-CA.pdf), the
[YSL-R596CR3G4B5C-C10](https://www.sparkfun.com/datasheets/Components/YSL-R596CR3G4B5C-C10.pdf) and its
[sister with a common anode](https://www.wiltronics.com.au/wp-content/uploads/datasheets/led-rgbca-common-anode-datasheet.pdf), the
milky ones of [SparkFun](https://www.sparkfun.com/products/9264) and [Adafruit](https://www.adafruit.com/product/302), and the
[KY-016](https://arduinomodules.info/ky-016-rgb-full-color-led-module/). Their libraries do what the documentation of
[gpiozero](https://gpiozero.readthedocs.io/en/stable/api_output.html#rgbled),
[colorzero](https://colorzero.readthedocs.io/en/latest/api_color.html),
[adafruit_rgbled](https://docs.circuitpython.org/projects/rgbled/en/latest/api.html),
[picozero](https://picozero.readthedocs.io/en/latest/api.html) and [RGBLed](https://github.com/wilmouths/RGBLed) says.

Text displays with 16 pins: the chip is Hitachi's [HD44780U](https://www.ele.uri.edu/courses/bme360/HD44780.pdf); the glass
and the light are those of Winstar's [WH1602B](https://cdn.ozdisan.com/public/product/assets/WH1602B-TMI-JT.pdf), Newhaven's
[NHD-0216K1Z](https://datasheet.sic-components.com/NHD-0216K1Z-NSW-BBW-L.pdf), Crystalfontz's
[CFAH1602A](https://www.crystalfontz.com/products/document/785/CFAH1602ARGHJP.pdf) and Sunlike's
[SD1602H](https://akizukidenshi.com/goodsaffix/SD1602HULB-XA-G-G.PDF). Their libraries are modelled on
[RPLCD](https://github.com/dbrgn/RPLCD), Adafruit's [newer](https://github.com/adafruit/Adafruit_CircuitPython_CharLCD) and
[older one](https://github.com/adafruit/Adafruit_Python_CharLCD), [python_lcd](https://github.com/dhylands/python_lcd) and
[LiquidCrystal](https://docs.arduino.cc/libraries/liquidcrystal/). That one has been compared with the real one: as machine
code it tells the display the same as the lab's, bit by bit, in all of its ten examples. In nine of them that happens at the
same moments within 0.7 ms; the tenth writes without a pause, and is a tenth faster here.

Memory cards: [how to use them](http://elm-chan.org/docs/mmc/mmc_e.html), by the author of FatFs; the data sheets of
[two](https://www.farnell.com/datasheets/4826200.pdf) [cards](https://docs.rs-online.com/da7c/A700000012186006.pdf); what
5 V do to them, from [Adafruit](https://learn.adafruit.com/adafruit-micro-sd-breakout-board-card-tutorial/look-out) and
[Analog Devices](https://www.analog.com/en/resources/app-notes/an-1443.html); and why cheap boards
[never let go of MISO](https://forum.arduino.cc/t/microsd-card-hardware-fault-fixed/625442). Their libraries are modelled on
[SD](https://docs.arduino.cc/libraries/sd/), [Espressif's](https://github.com/espressif/arduino-esp32/tree/master/libraries/SD)
of the same name, and MicroPython's
[sdcard](https://github.com/micropython/micropython-lib/blob/master/micropython/drivers/storage/sdcard/sdcard.py) and
[SDCard](https://docs.micropython.org/en/latest/library/machine.SDCard.html). Arduino's has been compared with the real one:
in 283,000 random operations on 1,200 cards it does the same as the lab's, and asks the card for the same blocks in the same
order. That an Uno bears 5 V at its 3.3 V pin follows from the regulator there, an [LP2985](https://www.ti.com/lit/gpn/LP2985).

Remote controls: Vishay's [TSOP382](https://www.electrokit.com/upload/product/41004/41004439/tsop382.pdf) for the receiver.
The languages are those of [IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote), with its numbers for them,
and of the [Linux kernel](https://www.kernel.org/doc/html/latest/userspace-api/media/rc/rc-protos.html). The libraries
are modelled on IRremote, [IRremoteESP8266](https://github.com/crankyoldgit/IRremoteESP8266),
[micropython_ir](https://github.com/peterhinch/micropython_ir), [python-evdev](https://python-evdev.readthedocs.io) and
[ir-keytable](https://manpages.debian.org/bookworm/ir-keytable/ir-keytable.1.en.html). None of the real ones has run
beside the lab's: what they say and print follows their documentation.

Linux: the [Bash Reference Manual](https://www.gnu.org/software/bash/manual/bash.html), and the
[sources of bash 5.2](https://ftp.gnu.org/gnu/bash/) for the words of its messages; Raspberry Pi's
[documentation](https://www.raspberrypi.com/documentation/computers/os.html) and its
[pinctrl](https://github.com/raspberrypi/utils/tree/master/pinctrl); Debian's manual pages for
[the tools of libgpiod](https://manpages.debian.org/trixie/gpiod/gpioget.1.en.html),
[i2c-tools](https://manpages.debian.org/trixie/i2c-tools/i2cdetect.8.en.html) and
[procps](https://manpages.debian.org/trixie/procps/top.1.en.html); systemd's manual on
[services](https://www.freedesktop.org/software/systemd/man/latest/systemd.service.html); and
[curl](https://curl.se/docs/manpage.html) with its sources. The shell has been compared with a real one, the bash 5.3
that comes with Git for Windows, line by line (see the checks); no Raspberry Pi has stood beside the lab, so what its own
commands print follows their documentation.

Computers that are called: the two-wire interface in the data sheet of the ATmega328P, Arduino's
[Wire](https://www.arduino.cc/en/reference/wire), the
[Wire of arduino-pico](https://arduino-pico.readthedocs.io/en/latest/wire.html), the
[I2C of arduino-esp32](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/i2c.html) and MicroPython's
[I2CTarget](https://docs.micropython.org/en/latest/library/machine.I2CTarget.html) with its tests, and the sources of all
four for what their pages leave open. Arduino's has been compared with the real one: as machine code on the chip that
calls, on the one that is called or on both, two pairs of sketches print the same 27 lines as with the lab's.

Keys, knobs and motors: Parallax's [4x4 keypad](https://cdn.sparkfun.com/assets/f/f/a/5/0/DS-16038.pdf), the
[KY-040](https://eclass.uth.gr/modules/document/file.php/E-CE_U_269/Sensors/Sensors_%20Datasheets/KY-040-Joy-IT.pdf), the
[KY-023](https://components101.com/modules/joystick-module), the
[HC-SR501](https://handsontec.com/dataspecs/sensor/PIR%20SR501%20Motion%20Sensor.pdf), the
[28BYJ-48](https://cdn.shopify.com/s/files/1/0015/7571/4865/files/datasheet_28BYJ-48.pdf), Texas Instruments'
[ULN2003A](https://www.ti.com/lit/ds/symlink/uln2003a.pdf), Allegro's
[A4988](https://www.pololu.com/file/0J450/a4988_DMOS_microstepping_driver_with_translator.pdf) on
[Pololu's board](https://www.pololu.com/product/1182), and the motors
[17HS4401](https://www.handsontec.com/dataspecs/17HS4401S.pdf) and
[17HS13-0404S](https://www.omc-stepperonline.com/nema-17-bipolar-1-8deg-26ncm-36-8oz-in-0-4a-12v-42x42x34mm-4-wires-17hs13-0404s1).
The libraries for them do what their documentation says. One has been compared with the real one: the Arduino IDE's `Stepper`,
as machine code, makes the same 1,108 steps in its four examples as the lab's, at most 5 ms apart after three seconds.

Cameras and pictures: Raspberry Pi's [camera modules](https://www.raspberrypi.com/documentation/accessories/camera.html) and
[camera software](https://www.raspberrypi.com/documentation/computers/camera_software.html), the modes of the
[first](https://hacmanchester.github.io/Tools.Ender6.Klipper/printer/setup/camera) and the
[third module](https://forums.balena.io/t/raspberry-pi-cam-module-3/370294/37) as others have listed them,
[esp32-camera](https://github.com/espressif/esp32-camera), its MicroPython modules
[`camera`](https://github.com/lemariva/micropython-camera-driver) and
[`acamera`](https://github.com/cnadler86/micropython-camera-API), [OpenCV 4.12](https://github.com/opencv/opencv/tree/4.12.0),
and for the angle sensors [AS5048A-Arduino](https://github.com/ZoetropeLabs/AS5048A-Arduino).

Neural networks: [ONNX](https://github.com/onnx/onnx) with its tests (Apache 2.0),
[onnxruntime](https://github.com/microsoft/onnxruntime), [LiteRT](https://github.com/google-ai-edge/LiteRT) (TensorFlow
Lite), [TensorFlow Lite Micro](https://github.com/tensorflow/tflite-micro),
[EloquentTinyML](https://github.com/eloquentarduino/EloquentTinyML) and
[microlite](https://github.com/mocleiri/tensorflow-micropython-examples). How long they take comes from measurements by
[ncnn](https://github.com/Tencent/ncnn/blob/master/benchmark/README.md), [Raspberry
Pi](https://www.raspberrypi.com/news/benchmarking-raspberry-pi-5/),
[Hackster](https://www.hackster.io/news/benchmarking-tensorflow-and-tensorflow-lite-on-raspberry-pi-5-b9156d58a6a2),
[Espressif](https://github.com/espressif/esp-tflite-micro) and, for the Pico,
[here](https://www.raspberrypi.com/news/a-big-bang-update-for-tensorflow-lite-for-microcontrollers/) and
[here](https://petewarden.com/2023/07/29/accelerating-ai-with-the-raspberry-pi-picos-dual-cores/). The network that reads
digits has learned them from E. Alpaydin and C. Kaynak's [Optical Recognition of Handwritten
Digits](https://archive.ics.uci.edu/dataset/80/optical+recognition+of+handwritten+digits) (1998, UCI Machine Learning
Repository, DOI 10.24432/C50P49, CC BY 4.0) and from digits drawn by a program; `reference/networks/train.py` makes it.

Wi-Fi: the ESP32's [`WebServer`](https://github.com/espressif/arduino-esp32/blob/master/libraries/WebServer/src/WebServer.cpp),
[`HTTPClient`](https://github.com/espressif/arduino-esp32/blob/master/libraries/HTTPClient/src/HTTPClient.cpp),
[events](https://github.com/espressif/arduino-esp32/blob/master/libraries/Network/src/NetworkEvents.h) and
[`esp_now.h`](https://github.com/espressif/esp-idf/blob/master/components/esp_wifi/include/esp_now.h), and
[ArduinoJson](https://github.com/bblanchon/ArduinoJson). Python's `socket`, `http`, `urllib` and `asyncio`,
[requests](https://github.com/psf/requests), [websockets](https://github.com/python-websockets/websockets) and
[Jinja2](https://github.com/pallets/jinja) have been compared with the lab's by running the same programs in both. The others
(Flask, `paho.mqtt`, `umqtt`, PubSubClient, ESPAsyncWebServer, WebSocketsServer, WiFiManager …) do what their documentation
says; they have not been compared with the real ones, and neither have the times that a radio needs.

### Checks of the simulator itself

`app_tests.exe` checks the program around the physics. It is built from the simulator's parts (`app/*.cpp`) without its
window, so it runs from a console, in about two minutes, and exits with 0 only if every check passes. Named parts run on
their own: `app_tests.exe bench rewind`.

| Feature | What is checked |
|---|---|
| Set-ups as text | every preset saved at a moment of its run, as a file and as one line, opens to the same parameters and moment to the last bit; two such runs stay identical; values beyond a slider are kept within it; other text is refused |
| CSV export | 101 rows for 1 s, 10 ms apart, 18 columns; ball 1's position agrees with its angle; energy stays constant without losses; after a rewind, rows up to the moment shown |
| Rewind | running on from a rewound moment arrives at exactly the same state, meeting every snapshot on the way |
| Undo | slider changes in a row as one step, undo and redo in order; undoing a preset brings back the run's time, moment, trail and data |
| Poincaré section | a nearly periodic motion stays at nearly one point, a chaotic one spreads over arm 2's angles; a crossing is where a fine run has arm 1 at 0° |
| Settings | kept and read back, also with LF line ends; a changed set-up comes back from its start; damaged lines are skipped |
| Themes | text, captions, buttons and curves contrast with their background as WCAG asks (4.5 : 1 for text, 3 : 1 for curves), in both themes |
| Ball drop | force, squash, touch and rebound agree with a separate calculation in SciPy, the falls with their closed form, and the forces shown add up to each ball's change of momentum; slow motion, steps and the height chart; every ball in the view and found by the mouse, in three sizes of window; no label over another; back at the pendulum, the run goes on to the last bit like one that never waited |
| Hardware bench | the six rigs do what they are for, and the review finds nothing against them; the mouse finds every card, dot, wire and part where it is shown, in three sizes of window; every part of the shelf can be dragged onto the board and onto the joints it fits, and undone; wires plugged, refused and unplugged; the ring, and a pull at a ball; a rewind over changed parts and a pull replays exactly; files and settings bring the bench back; 493 values typed as they are shown are read back; 150 random changes undone one by one |
| Circuit lab | the 73 ready circuits run and are drawn, and each of their 935 parts can be picked; an RGB LED looks as its crystals mix, and a click gives each colour its resistor; every dot of a text display is where it belongs, however it lies, a knob that stands wrong and a burnt-out light are mended by a click, and what one types runs along it; parts dragged from the shelf, wires drawn from pin to pin, values typed, a program typed, its mistake found and mended; 364 groups of parts moved, turned and mirrored at random keep their connections, or a message says what is new; undo and redo; the parts of the picture that are kept are what drawing them again would give; files and settings bring the circuit back; with all values shown, no words of any part are cut or lie over others, in three widths of window; a copy of everything stands beside it and is a circuit like it; a full sheet refuses more as a whole and can be saved and opened again; a circuit that is too large to simulate says so, and a step back it goes on; the lights of a ring and the needle on a colour display are drawn as their chips were told; the scope says when it leaves out the bits of a message, and shows them when it is asked to, also in the middle of one; the tab *Buses* lists who is there, what was said last, and that nobody answers; two computers on one bus list each other, and a board that sleeps is called so; time that a frame could not compute is made up for, and never more than that |
| Keys, knobs, motors | each key of a keypad is under the mouse where it is drawn, however the part is turned; a code typed with the mouse opens the lock; an encoder is dragged round its middle, pressed there, and the turning is one step to undo; a stick follows the mouse, stops at its rim and springs back; somebody walks past while the mouse holds the motion sensor; the panel counts the steps that an overloaded motor loses |
| Memory cards | what a program writes on a card is listed, grows before one's eyes, is opened and kept; a click takes the card out of its slot, whatever its program does with it, and puts it in again; files and a whole folder of this computer are put on it, opened, changed, named and erased, its program reads them, and undo takes all of it back; a picture on it is shown; one that no board can read is formatted; files dropped on the window go to the part under the mouse |
| Remote controls | each of the 144 keys of the six remote controls is under the mouse where it is drawn, however the part lies; a key that is held colours a lamp, another one switches it off, and the panel says what was sent; the mouse on a receiver is a hand before it: nothing is heard until it goes away |
| Real software | a program opens with the modules that it imports, a folder with all that belongs to it, several files as what they are; their tabs, changes, undo; what a program writes is shown and kept; a mistake in a module leads to its line; machine code runs on two chips while the circuit is changed, and is saved with it; without the Arduino IDE it is said what is missing; with it (left out where there is none), its compiler builds a sketch of several files, and what it finds wrong leads to the line; real Python waits until it is allowed to run, and then reads and sets the circuit's pins |
| Cameras and networks | a digit is drawn before the camera with the mouse, and the Raspberry Pi reads it; a step back, and it reads the one before; the tab *Network* shows its layers and answers the mouse, also while the program runs; a network's file dropped on the window; a program's window moved, resized, closed, with its sliders, keys and the mouse; a picture from a file |
| Wi-Fi | a board's page and its button work over a real connection, as a browser makes it; the router's panel shows who is there, its name is changed and the change taken back; a router is put beside a board that looks for one, and a second router gets a name of its own; a program in your computer's own Python talks with simulated boards, and with nobody else |
| Map of chaos | the GPU's single-precision map (or WARP's, without a GPU) agrees with a double-precision CPU run at 400 points, with and without losses, for flips within 5 s; no flip where the energy is too low |

`smoke_test.ps1` starts `DoublePendulum.exe`, checks that its window opens and that it keeps running and drawing, goes to
the ball drop, the hardware bench, the circuit lab and back, closes it as a user would and checks that it ends cleanly
(putting back the settings and the circuit that were there).

`build.bat strict test` builds everything with warnings as errors and runs the five sets of checks. On GitHub,
the *Checks* workflow (`.github/workflows/checks.yml`) does this with both Visual Studio and g++ on every push and
pull request, then runs the smoke test.

## The PPO agent

Press **`A`** (or the *Agent* button) and the pendulum gets two motors. One sits in the pivot (the *shoulder*,
±15 N·m) and drives arm 1; the other sits in the joint (the *elbow*, ±10 N·m) and drives arm 2 against arm 1. A
neural network trained with PPO sets both torques 50 times a second. From hanging at rest, it brings the pendulum up
in about a second and balances it upside down. Drag a ball and throw it, and the agent catches the pendulum again
([Results](#results) shows how hard a throw it handles).
The motors appear on the rig: behind the bearing block for the shoulder, on the elbow's axle for the elbow. Their
torques are drawn as arcs around the bearings, with an arrowhead the way they turn (arm 1's colour for the
shoulder, arm 2's for the elbow), and listed in the panel. The motors' work enters the energy accounting.

* Agent mode runs on the pendulum the policy was trained on (by default the prototype's), and it takes over the
  motion as it is. `R` then starts a swing-up from hanging at rest; after a throw, it replays the throw.
* The sliders still work, so you can see how the policy copes with a pendulum it was not trained on: heavier
  balls, friction, air, other gravity. An agent trained for heavier balls comes along too (see
  [Robust to heavier balls and delays](#robust-to-heavier-balls-and-delays)). Loading a preset switches the agent off.
* The policy is read from `policy.ckpt` next to `DoublePendulum.exe`. You can also name a file on the command line
  (`DoublePendulum.exe runs\seed2.ckpt`) or drop a `.ckpt` file on the window. The file is watched: while
  `ppo_train` runs, the window switches to every better policy as soon as it is saved, so you can watch the agent
  learn.
* A policy trained with `--lqr-handover 1` hands the pendulum to an LQR controller near the top (see
  [LQR handover](#lqr-handover)); the badge then reads *LQR*.

### The task

| | |
|---|---|
| Motors | Shoulder ±15 N·m, elbow ±10 N·m. Holding both arms out level would take 29 N·m at the shoulder. Folded, with ball 2 straight below or above the pivot, no pose takes more than 9.81 N·m at either joint, so these motors can lift the pendulum without swinging it, and the agent does (see [Does it really learn, or does it cheat?](#does-it-really-learn-or-does-it-cheat)) |
| Observation | cos θ₁, sin θ₁, cos θ₂, sin θ₂, ω₁, ω₂, normalised with their running mean and variance |
| Action | One number per motor, clipped to [−1, 1] and scaled by the motor's limit. It is held for 20 ms (50 Hz control), as a digital controller would |
| Physics | The simulator's own engine: RK4 with 2 ms steps, 10 per action |
| Episode | 10 s. Half start hanging (within ±0.05 rad and rad/s), half in a random state (any angles, speeds up to 2 rad/s). `--upright-start` can start a share near upright instead, as a curriculum (off by default). `--ball-min`, `--ball-max`, `--delay-min` and `--delay-max` give every episode balls and a delay of its own (off by default; see [Robust to heavier balls and delays](#robust-to-heavier-balls-and-delays)) |
| Reward per second | h + u − 0.02·u·(ω₁² + ω₂²) − 0.01·\|a\|². Here h is the tip height (0 hanging … 1 upright), u = exp(−(e₁² + e₂²) / (2·0.3²)) with e₁, e₂ the arms' angles from upright, and a is the action |
| Termination | An arm turning faster than 20 rad/s (a safety cut-out). The time limit is a *truncation*: the motion would have gone on, so the learner bootstraps from the value of the last state |
| Success | Both arms within 10° of upright for 2 s without a break. The time to success is when that stretch began |

### Training

```bat
ppo_train                          :: train with the defaults (5 M steps) into policy.ckpt
ppo_train --total-steps 2e6 --seed 7 --out runs\seed7.ckpt
ppo_train --actuation elbow --lqr-handover 1 --gamma 0.995 --out runs\my_acrobot.ckpt   :: the acrobot, LQR near the top
ppo_train eval policy.ckpt         :: 100 episodes on seeds never seen in training
ppo_train eval policy.ckpt --random-start 1 --start-speed 6    :: ...from random states, up to 6 rad/s
ppo_train eval policy.ckpt --upright-start 1 --upright-noise 0.1   :: ...the balance alone, from near upright
ppo_train eval policy.ckpt --balls 1.2 --delay 0.04    :: ...with balls 20 % heavier, acting 40 ms late
ppo_train export policy.ckpt       :: policy.onnx and policy.json, for other programs
ppo_train options                  :: every option, with its default
```

Each update prints one line: the return and success rate of the last 100 training episodes, the losses, the
entropy, the approximate KL divergence, the clip fraction, the explained variance and the policy's standard
deviation. The same values go to a CSV file next to the checkpoint (`policy_log.csv`). Every 10 updates, the
deterministic policy is evaluated on 20 fixed hanging starts. It is saved if it is the best so far: more
successes first, then a higher return. `Ctrl+C` stops after the current update, and the best policy is already on
disk. When a new run first saves over an existing checkpoint, the old one is kept as `.bak`.

Training is reproducible: the same program and seed give bit-identical networks, whatever the number of threads.
Another compiler, or other code in the program, can round the last digit of a sine differently, and training
amplifies that into a run of its own. Today's `ppo_train`, which has the exporter in it, therefore leaves the shipped
run after 4 updates; its policy is as good (1000 of 1000 new swing-ups stand, after 1.00 s on average). A program
with only the trainer in it repeats the shipped run to the last bit.

With the defaults it runs at about 11 500 steps per second on the 8 threads of a mid-range laptop CPU (i5-1135G7), so
the 5 M steps take about 7 minutes. On battery power the same laptop ran three to four times slower. The agent can
swing up after a few hundred thousand steps; the rest of the run makes it faster and steadier.

`ppo_train options` lists all 60 options. The pendulum and the task can be changed as well. For example,
`--length1 0.5 --ball2 0.2 --friction 0.001 --air-density 1.225` trains for another pendulum, `--torque1 8`
weakens the shoulder motor, and `--actuation elbow` leaves only the elbow motor (the "acrobot": PPO alone learns its
swing-up but not its balance; with `--lqr-handover 1` an LQR controller takes over near the top, see
[The acrobot](#the-acrobot-elbow-motor-only)).
A checkpoint stores its whole configuration, so the simulator always runs a policy on the pendulum it was trained
for.

### Results

The shipped `policy.ckpt` is what `ppo_train` produced with the default settings (seed 1). It is the best of that
run's evaluations, reached after 3.97 M of its 5 M steps. These are its results with `ppo_train eval` on 1000
seeds never used in training:

| Start | Success | Time to success (mean / worst) | Upright at the end |
|---|---|---|---|
| Hanging nearly at rest | 1000 / 1000 | 0.96 s / 1.00 s | 1000 / 1000 |
| The same, with sampled (exploring) actions | 1000 / 1000 | 0.97 s / 1.02 s | 1000 / 1000 |
| Random state, speeds up to 2 rad/s (as in training) | 1000 / 1000 | 1.92 s / 6.12 s | 1000 / 1000 |
| Random state, speeds up to 6 rad/s | 1000 / 1000 | 2.09 s / 7.44 s | 1000 / 1000 |
| Random state, speeds up to 10 rad/s | 995 / 1000 | 2.27 s / 7.14 s | 996 / 1000 (4 safety cut-outs) |

The run's log (`policy_log.csv`) shows how it learned:

* After 246 k steps, all 20 evaluation swing-ups succeeded for the first time, taking 3.0 s on average.
* By 410 k steps the swing-up took 1.08 s.
* By the end of the run it took 0.96 s, and the policy's standard deviation had shrunk from 1.0 to 0.13.

Two more seeds, trained for 1.5 M steps, also had all 20 evaluation swing-ups succeed after 287 k steps. Their best
policies swing up from hanging in 1000 / 1000 new episodes, in 1.04 s (seed 2) and 1.02 s (seed 3) on average.

### Does it really learn, or does it cheat?

`learning_check.exe` answers both questions for a checkpoint, in about a minute (`policy.ckpt`, unless you name
another). It flies the policy from new starts, reads the log of its training, repeats the first 330 k steps of that
training while testing the policy after every update, and looks for nine ways to earn the reward without doing the
task. In short: **it learns, and the finished policy does not cheat. The reward does have a soft spot, and most
training runs pass through it for a short while.**

It learns a skill, not a motion:

* It stands in 200 of 200 new swing-ups. The same network before training, random torques and idle motors stand in none.
* Its torques, replayed without looking at the pendulum, stand again only from exactly the same start. From
  0.000001 rad away they drop it in 100 of 100 runs, after 3.5 s on average. The policy stands in all 100.
* At the top it makes a small error 9.5 % smaller every 20 ms. With the motors off, the error grows by 12.3 %.
* The reward is what teaches it. Trained without one, it does not learn to stand.

This is how it learns (the repeated training, g++ build). The success rate shows nothing for 250 k steps, in which the
arms whirl over the top, but the feedback at the top gets better all the while. When it starts to shrink errors instead of
letting them grow, the policy goes from never standing to always standing within 20 k steps:

| Steps | Reward from hanging, of 20 | Stands | A small error at the top, in 20 ms |
|---|---|---|---|
| 4 k | 0.0 | 0 % | grows 12.4 % |
| 82 k | 4.6 | 0 % | grows 6.3 % |
| 164 k | 6.4 | 0 % | grows 3.6 % |
| 246 k | 7.5 | 0 % | grows 0.9 % |
| 266 k | 15.4 | 100 % | shrinks 1.8 % |
| 328 k | 16.0 | 100 % | shrinks 4.8 % |
| 3.97 M (`policy.ckpt`) | 18.5 | 100 % | shrinks 9.5 % |

Does it cheat?

* **The finished policy does not.** No state pays more than standing straight up at rest (2.00 per second), and 97.6 % of
  what the policy earns comes from within 10° of upright. It does not lean (0.4°) or shake the motors, and it does not live
  off the simulation's errors: with time steps 40 times finer its path changes by 7·10⁻¹⁰ rad. Trained on 10 s, it
  still stands after 10 minutes.
* **The soft spot:** leaning just outside the test's 10° pays up to 92 % of standing, and most training runs pass
  through it. Tested after every update, 11 of 16 runs (seeds 1 to 16) stayed up 10° to 28° off upright for 4 k to
  12 k steps, and earned up to 83 % of the reward without one success. Then they straightened up, because standing
  pays more; all 16 stood after 205 k to 350 k steps. Rarer tests mostly miss this. In the shipped logs, with 41 k
  steps from test to test, only `runs/seed2_log.csv` shows it: a return of 13.1 with no success after 246 k steps.
  The finished `seed2.ckpt` leans 0.75°. So judge an agent by its success rate, not by its return.
* **A narrower bonus does not close it.** With `--upright-sigma 0.1` instead of 0.3 leaning pays at most 61 %, and no
  run earned more than 60 % without standing. But 13 of 16 runs still leaned, and not for less time: 9.5 k steps on
  average against 4.6 k (p = 0.08), one of them for 41 k. With 0.2 and with 0.15, 4 of 8 runs did. A likely reason: a
  narrow bonus does not reach the arms where they lean. At 15° off, straightening up by 1° earns 2.5 % more with the
  default, but only 0.2 % more with 0.1. The finished agents are about as good (0.3, 0.15 and 0.1, three seeds each,
  1.6 M steps): all nine stand in 200 of 200 swing-ups, after 1.0 s, and none cheats. The narrower ones rest a little
  straighter, 0.1° to 0.6° off instead of 0.6° to 0.7°, but one with 0.1 stands from only 88.5 % of the random
  states, the others from 97.5 % or more. So 0.3 is still the default.
* **The acrobot without the LQR** (`runs/acrobot.ckpt`) does earn without standing: 8.9 of 20, for carrying the arms
  over the top again and again. The program flags it, as it does an agent paid for speed (`--w-speed -0.05`).

What it did not learn:

* **To swing.** It lifts the pendulum folded: the tip never sinks on the way up, and holding the poses it passes through
  takes at most 9.9 N·m at the shoulder and 9.8 N·m at the elbow. With balls 50 % heavier the motors at their limits
  cannot lift it, and it never gets up, though it still balances them. An agent that has to swing learns that too: see
  [Swinging up with half-strength motors](#swinging-up-with-half-strength-motors) and
  [Robust to heavier balls and delays](#robust-to-heavier-balls-and-delays).
* **Anything out of a controller's reach.** An LQR controller that is given the physics does the whole two-motor task as
  well, a little slower (1.25 s from hanging instead of 0.96 s). The agent had to find out by trying.
* **To cope with delays.** Acting 40 ms late it still stands, but sways by 6°. At 60 ms it stays up, but sways by 16° and
  fails the test. An agent trained with delays copes with them: see
  [Robust to heavier balls and delays](#robust-to-heavier-balls-and-delays).

The options of `ppo_train` change the repeated training only: `learning_check --w-height 0 --w-upright 0 --w-speed 0
--w-control 0` is the training without a reward. `--csv FILE` saves the table of the training, `--train-steps 0` skips it.

### Swinging up with half-strength motors

The default motors can lift the pendulum, so the default agent never had to swing it. With half the torque, 7.5 and
5 N·m, there is no slow way up. Both arms have to pass the level pose, and holding them there takes at least 9.81 N·m at
the shoulder (arm 1) and 9.81 N·m at the elbow (arm 2). Only momentum gets it up, and PPO learns to use it:

```bat
ppo_train --torque1 7.5 --torque2 5 --gamma 0.995 --out runs\my_half_motors.ckpt   :: about 9 minutes
learning_check runs\half_motors.ckpt                  :: the checks of the last section
DoublePendulum.exe runs\half_motors.ckpt              :: watch it
```

`runs/half_motors.ckpt` is what the first command produced. It stands in 1000 of 1000 new swing-ups, after 1.87 s on
average and 1.92 s at worst. It swings arm 1 out to about 42°, with arm 2 folded to the other side, lets both fall back
through the bottom, and takes that speed up the other side. All nine checks for cheating are clean. This is how often
three controllers stand with the same half-strength motors, from 1000 new starts of each kind:

| | From hanging | Near the top | Random state |
|---|---|---|---|
| Trained with these motors (`runs/half_motors.ckpt`) | 100 % | 100 % | 91.8 % |
| Trained with the default motors (`policy.ckpt`) | 0 % | 100 % | 5.7 % |
| An LQR controller that is given the physics | 0 % | 100 % | 4.3 % |

* **It takes longer to learn.** All 20 evaluation swing-ups succeeded for the first time after 1.43 M steps, instead of
  246 k with the default motors. Again, that is when the policy starts to shrink small errors at the top instead of
  letting them grow; it did not lean on the way. `learning_check` repeats only the first 330 k steps, in which nothing
  stands yet. With `--train-steps 1600000` it shows the whole way, in about 4 minutes.
* **Not every run learns it.** Of seven trial runs (2.5 M steps each), six stood in 200 of 200 new swing-ups. The seventh,
  seed 2 with the default γ = 0.99, never stood, not even after 5 M steps. It settled for whirling the arms over the top,
  which earns 5 of 20, and `learning_check` flags it. The other six had all 20 evaluation swing-ups succeed after 1.0 M to
  1.3 M steps, so if none has succeeded after 2 M, try another seed.
* **γ = 0.995 looks better than 0.99**, but three runs with it are too few to be sure. All three learned it, stood sooner
  (1.9 s to 2.1 s, instead of 2.1 s to 2.4 s) and did so from more of the random states (69 % to 87 %, instead of 44 % to
  74 %).
* **What it did not learn:** from 3.4 % of the random states it never stands, not even in a minute. It keeps circling
  slowly over the top instead. (Another 5 % only need more than the 10 s.) It also has little strength to spare: with balls
  20 % heavier it gets up in 66 % of the swing-ups, and with motors another 20 % weaker in 47 %.

### Robust to heavier balls and delays

The default agent only copes with roughly the pendulum it was trained on. It never gets balls 50 % heavier up, and if it
acts 60 ms after reading the pendulum, it sways too much to pass the test. `ppo_train` can give every episode balls and a
delay of its own, without telling the agent which, so that one network has to learn to cope with all of them:

```bat
ppo_train --ball-min 0.8 --ball-max 1.8 --delay-max 0.08 --eval-episodes 100 --seed 6 --out runs\my_robust.ckpt
ppo_train eval runs\robust.ckpt --balls 1.5 --delay 0.06   :: test it with balls 50 % heavier, acting 60 ms late
learning_check runs\robust.ckpt                            :: does it really learn, does it cheat?
DoublePendulum.exe runs\robust.ckpt                        :: watch it, and make the balls heavier with the sliders
```

`runs/robust.ckpt` is what the first command produced in the g++ build (another compiler rounds differently, which is like
another seed). Each ball weighed 0.8 to 1.8 times as much as usual, drawn evenly and independently of the other, and the
delay was 0, 20, 40, 60 or 80 ms. This is how often the two agents stand in 1000 new starts of each kind, and after how
long on average:

| | Default agent, from hanging | Robust agent, from hanging | Default agent, random state | Robust agent, random state |
|---|---|---|---|---|
| Usual balls, no delay | 100 %, 0.96 s | 100 %, 1.23 s | 100 % | 100 % |
| Balls 50 % heavier | 0 % | 100 %, 2.41 s | 40.8 % | 95.2 % |
| Acting 60 ms late | 0 % | 100 %, 1.28 s | 0 % | 99.9 % |
| Both | 0 % | 100 %, 2.38 s | 25.0 % | 82.1 % |
| Balls 80 % heavier, acting 80 ms late | 0 % | 100 %, 2.46 s | 0 % | 53.5 % |

* **It lifts or swings, whichever it takes.** It lifts the usual balls straight up, folded, as the default agent does.
  Balls 50 % heavier cannot be lifted slowly with these motors, so the same network swings them: it raises the tip about
  half way, lets the pendulum fall back through the bottom, and takes that speed up the other side.
* **It corrects more gently.** At the top the default agent answers a tilt of arm 1 with 299 N·m per radian at the
  shoulder, this one with 96. A strong correction that comes late overshoots: the default agent's feedback, linearised, is
  steady only up to about 10 ms of delay, this one's up to about 70 ms, and up to 100 ms with balls 50 % heavier. A
  little beyond that an agent sways without falling: this one by 6° at 80 ms, which still passes the test.
* **What it costs.** With the usual balls and no delay it takes 1.23 s instead of 0.96 s to stand, and it leans 0.9° at
  rest instead of 0.4°. A kick of 2 rad/s makes it fall in 50 % of the directions instead of 40 %, but it always gets up
  again. From random states with speeds up to 10 rad/s it stands in 98.6 %, instead of 99.5 %.
* **It takes longer to learn, and the seed matters.** All 100 test swing-ups of its training succeeded for the first time
  after 2.29 M steps. With balls and delays drawn as in training, it stands in 999 of 1000 new swing-ups. It is the best
  of seven runs: the other six, stopped after 4.1 M steps because they had levelled off, stand in 85 % to 96 % of them,
  and with balls 80 % heavier and 80 ms of delay only in 16 % to 79 %.
* **Its limits.** With balls 20 % *lighter* and 80 ms of delay it never passes, although both were in its training: it
  stays up, but sways by 11°. Acting 100 ms late, it gets up only if the balls are 80 % to 100 % heavier. Balls twice as
  heavy, which it never saw in training, are no problem from hanging (1000 of 1000). From random states heavy balls remain
  hard: with balls 80 % heavier and 80 ms of delay, 27 of 100 runs did not stand even within a minute. They circled over
  the top instead.

All nine checks for cheating are clean, with the usual balls and with balls 50 % heavier. The simulator itself acts
without delay; `ppo_train eval` and `learning_check` test delays.

### The acrobot (elbow motor only)

`ppo_train --actuation elbow` trains the same task with only the elbow motor (±10 N·m). On its own, PPO learns the
swing-up but not the balance; with an LQR controller taking over near the top, 99.8 % of the swing-ups end balanced
(see [LQR handover](#lqr-handover)). Without the LQR, these are three runs, tested on 1000 new seeds each:

| Run | From hanging | Balance alone: starts off upright by up to 0.02 rad and rad/s | ... up to 0.05 |
|---|---|---|---|
| Default settings, 5 M steps (`runs/acrobot.ckpt`) | 3.0 % | 16.6 % | 6.6 % |
| Curriculum: half the starts near upright (`--upright-start 0.5 --upright-noise 0.05`), initial standard deviation 0.37, 10 M steps | 0.4 % | 13.3 % | 5.5 % |
| The same with γ = 0.995 (`runs/acrobot_curriculum.ckpt`) | 6.5 % | 21.3 % | 9.7 % |
| For comparison: an LQR controller (linearised at the top, 50 Hz, clipped to ±10 N·m) in the same environment | (cannot swing up) | 100 % | 76 % |

The swing-up is quick: the default policy reaches the top about 2.3 s after starting from hanging. Holding it there
is the problem. The elbow motor cannot push against the ground. It can only bend arm 2 to move the centre of mass,
and 10 N·m barely holds arm 2 out level (that takes 9.81 N·m). Even the LQR controller, started near upright, is
sure to catch the pendulum only within about 2° and a few hundredths of a rad/s of it, and it needs about 4 N·m per
degree of tilt of arm 1. A policy has to learn this narrow, high-gain feedback, and has to steer its swing-up into
that small window.

A likely reason why PPO did not learn it: the policy's exploration noise shrank long before the balance was
learned, to a standard deviation of 0.015 of full torque in the curriculum runs. PPO's clipping then lets the policy
change only a little per update. Much longer training, an entropy bonus (`--ent-coef`) to keep exploring or a
sharper upright reward (`--upright-sigma`) might still help; none of them was tried. What does work is the usual
engineering answer, the handover below.

### LQR handover

`--lqr-handover 1` lets the network swing the pendulum up, and near the top a linear-quadratic regulator (LQR,
`rl/lqr.hpp`) takes over the motors. The LQR is designed from the task's own physics when training or the simulator
first needs it, which takes about a second:

1. One control step (the torques held for 20 ms, RK4 as in training) is linearised around upright at rest, by
   central differences.
2. The discrete Riccati equation is solved by iteration, with weights Q = diag(10, 10, 1, 1) on the arms' angles
   from upright and their angular velocities, and R = 1 per (N·m)² of torque. For the acrobot the gain comes out at
   245.6, 121.8, 93.5 and 57.1 N·m per rad and rad/s, the same as an independent design in Python with SciPy.
3. Where the clipped controller works is measured by simulating the full physics: the region V(x) = xᵀPx ≤ c of
   its cost-to-go, with c the largest value for which all of 128 test states on the region's boundary are caught.
   For the acrobot, the region reaches 0.5° to 12.8° from upright at rest, depending on the direction, and 99.7 % of
   the states inside it are caught.

`--lqr-lookahead` sets when the LQR takes over:

* **Look-ahead** (the default, 3 s). Before each control step in which the network drives and both arms are above
  horizontal, the LQR is simulated from the current state for up to 3 s, with the same physics. If the simulation
  catches the pendulum (V falls below c/1000 before an arm falls past horizontal), the LQR takes over. It keeps the
  motors as long as V stays at or below the highest value the simulation predicted; in training the pendulum
  follows the prediction exactly (unless its balls or delay vary, which the LQR is not told). If V goes higher (in the
  simulator, when you push the pendulum), it looks ahead again, and hands the pendulum back to the network if it can no
  longer catch it. For the acrobot at rest this reaches 2.2° to 52.4° from upright, and it also catches many moving
  states outside the region.
* **Region** (`--lqr-lookahead 0`). The LQR takes over inside the region V ≤ c and keeps the motors until V passes
  50c (on the way to a catch V can rise to about 40c).

The look-ahead trusts the model completely. That holds here, where it simulates the same physics as the
environment; on a real pendulum, model errors would make some of the catches it predicts fail.

The handover is part of the environment, so training learns to steer the swing-up to where the LQR can catch it.
These are the results from hanging on 1000 new seeds: the success rate in 10 s, and the mean time to success.

| Elbow motor only | Region rule | Look-ahead rule |
|---|---|---|
| Trained without handover (`runs/acrobot.ckpt`; 3.0 % without the LQR) | 9.4 %, 2.4 s | 60.1 %, 2.8 s |
| Trained with the region rule, γ = 0.99 (`runs/acrobot_lqr.ckpt`) | 62.4 %, 4.7 s | 80.6 %, 2.6 s |
| Trained with the region rule, γ = 0.995 (`runs/acrobot_lqr_g995.ckpt`) | 71.9 %, 2.3 s | **99.8 %, 2.6 s** |
| Trained with the look-ahead rule, γ = 0.995 (`runs/acrobot_lookahead.ckpt`) | 5.9 %, 7.1 s | 99.6 %, 5.0 s |

Under the region rule, every failed swing-up of the γ = 0.995 policy came within 10° of upright, and half of them
within 3.2°: near-misses just outside the region. The look-ahead catches them without retraining. Training again
with the look-ahead in place (same settings and seed) did not do better: that policy succeeds about as often, but
swings up in 5.0 s instead of 2.6 s, and it depends on the look-ahead (5.9 % under the region rule). With 20 s
instead of 10, none of the look-ahead numbers changes, and only two region-rule numbers change, a little
(62.4 % → 64.4 %, 5.9 % → 6.0 %): the policies catch the pendulum on their first approach, or rarely later.
`ppo_train eval` also takes `--lqr-lookahead`, so `--lqr-lookahead 0` measures a policy under the region rule.

Watch the best one with `DoublePendulum.exe runs\acrobot_lqr_g995.ckpt`. The badge reads *LQR* while the
controller holds the pendulum. The header's "60 % of its tests" is the share of the 20 test swing-ups it was chosen
on during training, which used the region rule.

### Exporting a policy

```bat
ppo_train export policy.ckpt                                :: policy.onnx and policy.json
ppo_train export runs\acrobot_lqr_g995.ckpt --out acrobot   :: acrobot.onnx and acrobot.json
python check_export.py policy.json                          :: checks both files against the C++ policy
```

`ppo_train export` writes a trained policy as two files for other programs. The shipped policy's two files are in
this folder, and the best acrobot's (`acrobot_lqr_g995`, with its LQR) are in `runs/`.

* **`policy.onnx`**: the policy network as an ONNX model (opset 13, float32) with the observation normaliser built
  in, so it takes raw observations. Input `observation` [N, 6]; outputs `action` [N, motors], the action the agent
  runs, in [−1, 1]; `value` [N, 1], the critic's estimate; and `action_mean` [N, motors], the action before the clip.
  It uses five common operators (Sub, Div, Clip, Gemm, Tanh), so any ONNX runtime can run it; it was tested with
  onnxruntime. Its metadata records the motors, their torque limits, the control period and the configuration.
* **`policy.json`**: every number of the policy, in full double precision. The network's parameters carry the names
  CleanRL's PPO gives them, the usual PyTorch form of the skeleton's actor mean, learned log std and critic
  (`actor_mean.0.weight` [64, 6] … `actor_mean.4.bias`, `actor_logstd` [1, motors], `critic.0.weight` …
  `critic.4.bias`), so `load_state_dict` takes them as they are. The file also holds the normaliser (`mean`, `var`,
  `count`, `epsilon`, `clip`), the observation and action layouts, the whole configuration, a handover policy's LQR
  (gain K, cost matrix P and takeover rule) and 8 worked examples: states with the observation, action and value the
  C++ policy computes for them.

The observation is cos θ₁, sin θ₁, cos θ₂, sin θ₂, ω₁, ω₂ (rad/s), each angle measured from hanging straight down,
counterclockwise. Each motor's torque is its action times its torque limit, held for 20 ms. For `policy.ckpt`:

```python
import numpy as np, onnxruntime as ort
policy = ort.InferenceSession("policy.onnx")
obs = np.array([[1, 0, 1, 0, 0, 0]], np.float32)    # hanging at rest
action, value, action_mean = policy.run(None, {"observation": obs})
torques = action[0] * [15, 10]                       # N·m: shoulder, elbow
```

`check_export.py` rebuilds the policy three ways and compares each with the worked examples: in NumPy from the
`.json` (to 2·10⁻¹⁵), with onnxruntime from the `.onnx` (to 6·10⁻⁷, as float32 allows), and as a PyTorch module
loaded with `load_state_dict(strict=True)` (to 2·10⁻¹⁵). For a handover policy it checks the LQR too. It needs only
NumPy, and uses onnxruntime and PyTorch when they are installed; `--save-pt FILE` also saves the policy for
`torch.load`. The script doubles as an example of using both files from Python.

The ONNX model holds only the network. A handover policy's LQR is in the `.json`: its action is clip(−K x, −1, 1),
where x holds the arms' angles from upright and their speeds, and its region rule compares xᵀP x with a threshold.
The look-ahead rule (the default) also simulates the pendulum, whose parameters are in the configuration. The numbers
the export computes (the LQR, and the examples' outputs) can differ in their last digits between a g++ and a Visual
Studio build, whose maths libraries differ. The parameters, the normaliser and the `.onnx` file are identical.

`rl_tests.exe` checks the export with no other software: it decodes the `.onnx` file and runs its graph with its own
float32 code, and reads the `.json` back with a strict parser (see [PPO checks](#ppo-checks)). To test that check,
five bugs were planted one at a time in a copy of the exporter: numbers written with too few digits, transposed
weights, a missing square root in the normaliser, a hard-coded clip, and unclipped worked examples. The check failed
on each one, and named the file that was wrong.

### From the Python skeleton to C++

The code keeps the skeleton's modules, names and return values. Each Python file became a header in `rl/`, and the
pieces PyTorch and Gym would have provided are written out as well.

| Skeleton | C++ | Notes |
|---|---|---|
| `config.py` `Config` | `rl/config.hpp` `Config` | All of the skeleton's fields, plus the network size, evaluation and output settings and the task (`EnvConfig`). Every field is a command-line option and is saved in the checkpoint |
| `networks.py` `ActorCritic` | `rl/networks.hpp` | Gaussian policy: a tanh MLP for the mean and a learned, state-independent log std; a separate tanh MLP critic; orthogonal initialisation. `get_value` gives values of shape [N]. `get_action_and_value` returns action, log_prob, entropy and value; it samples, or scores a given action. `act` gives the mean action for evaluation. `backward` is the hand-written gradient |
| `normalize.py` `RunningNorm` | `rl/normalize.hpp` | `update` (parallel mean/variance merge, Chan et al.), `normalize` (with clipping), `state_dict` / `load_state_dict`, saved with the checkpoint |
| `buffer.py` `RolloutBuffer` | `rl/buffer.hpp` | `add`, `compute_gae(last_value, last_done, gamma, lam)`, `minibatches(batch_size)`: obs, actions, old_logp, advantages, returns (and the old values, for the optional clipped value loss) |
| `rollout.py` `collect_rollout` | `rl/rollout.hpp` | Returns last_obs, last_done and stats (episode returns, lengths, successes). Terminated and truncated episodes are told apart: a truncated step's reward gets γ·V(final observation) added, a terminated one gets nothing |
| `ppo.py` `ppo_update` | `rl/ppo.hpp` | Returns policy_loss, value_loss, entropy, approx_kl, clip_fraction and explained_variance (and the gradient norm) |
| `evaluate.py` `evaluate` | `rl/evaluate.hpp` | Returns success_rate, mean_time_to_success and per-seed results; deterministic or sampled actions |
| `train.py` `train` | `rl/train.hpp` | Seeds, environment setup, the update loop, linear LR annealing, console and CSV logging, checkpoints of the best policy |
| (PyTorch, Gym) | `rl/nn.hpp`, `rl/env.hpp`, `rl/task.hpp`, `rl/parallel.hpp`, `rl/checkpoint.hpp` | Matrices, MLP forward and backward passes, orthogonal initialisation, Adam, gradient clipping and random numbers; the environment and the task's pieces (observation, action, reward, success); a thread pool; the checkpoint file format |

### Implementation notes

* **PPO:** the clipped surrogate objective (ε = 0.2) with GAE (γ = 0.99, λ = 0.95). Advantages are normalised per
  minibatch. The loss is policy loss + 0.5 × value loss − ent_coef × entropy (ent_coef is 0 by default; PPO2's
  clipped value loss is available with `--clip-vloss`). Each update runs 10 epochs of 512-sample minibatches over
  a rollout of 16 environments × 256 steps. The global gradient norm is clipped to 0.5, and Adam (lr 3·10⁻⁴,
  ε = 10⁻⁵) anneals linearly to 0. `--target-kl` ends an update early.
* **Diagnostics:** approx_kl = mean((r − 1) − log r), which is never negative and has low variance; explained
  variance = 1 − Var(R − V) / Var(R).
* **Networks:** 64-64 tanh hidden layers for both actor and critic (9 413 parameters), orthogonal initialisation
  with gain √2, 0.01 for the action mean and 1 for the value, and an initial log std of 0. The backward pass is
  written by hand and checked against finite differences.
* **Speed:** environments step in parallel, and so do the slices of each minibatch. The work is split into a
  fixed number of parts and combined in a fixed order, so results do not depend on the thread count.
* **Checkpoints:** a binary file with the configuration as text, the network, the normaliser statistics and the
  training record, protected by a checksum. It is written to a temporary file and then renamed into place, so a
  reader never sees half a file. That is what lets the simulator reload it while training runs.

### PPO checks

`rl_tests.exe` checks every part against independent maths. These are the latest results:

| Check | Result |
|---|---|
| Random numbers (xoshiro256\*\*, Box–Muller): reproducible; moments of 10⁶ samples | uniform: mean 0.4999, variance 0.08338 (1/12 = 0.08333); normal: mean 0.0004, variance 0.9990, kurtosis 3.000 |
| Orthogonal initialisation, 5 shapes | rows or columns orthonormal (× gain) to 2·10⁻¹⁵ |
| MLP back-propagation vs finite differences, all 111 parameters of a 5-7-6-3 tanh network | max error 3·10⁻¹⁰ of the largest gradient |
| The whole PPO loss vs finite differences, all 673 parameters (actor, log std, critic), 70 % of the ratios clipped | max error 4·10⁻¹⁰ (plain value loss) and 5·10⁻¹⁰ (clipped value loss); bit-identical with 4 threads |
| Gaussian policy: log-probabilities vs the formula; 200 000 samples | log-prob error 4·10⁻¹⁵; sample mean within 0.001 sd, spread within 0.24 %; entropy 2.6379, Monte Carlo estimate 2.6339 |
| GAE vs explicit sums of TD errors, with random episode ends | 1·10⁻¹⁵; with λ = 1 the returns equal the discounted reward sums (8·10⁻¹⁶) |
| Running normaliser: 12 batches vs the statistics of all the data | 8·10⁻¹⁵ |
| Adam vs its formulas; a badly scaled quadratic; gradient clipping | 2·10⁻¹⁶; minimum found to 9·10⁻¹⁶; a norm of 5 clipped to 0.5 |
| Minibatches | every sample exactly once, with all its fields |
| Environment with the motors off vs the simulator's own steps (rods, friction, drag) | identical to the last bit; holding torques keep the arms still (drift 0) |
| Episodes | the time limit truncates (after 50 steps of a 1 s episode); 25 rad/s trips the cut-out; rewards and success timing as specified; start states come out in the asked shares (hanging / random / near upright) |
| Episodes with balls and a delay of their own, 4000 of them | weights spread evenly over their range (0.8 to 1.8 times, mean 1.31 and 1.30), independently for the two balls (correlation 0.02), each of four delays in a quarter; the physics is identical to the simulator's own steps to the last bit; the policy sees exactly the state of that many steps ago; the start states are the same as without; settings that make no sense are refused |
| Rollouts | only time-limit ends get γ·V(final observation) added; cut-outs get nothing; done flags mark each episode's first step |
| Checkpoints and options | read back bit-identical; a flipped bit or a cut-short file is refused; bad options are rejected |
| PPO on a contextual bandit with a known best action | mean squared miss 0.893 before, 0.0022 after 60 updates |
| LQR design, for the elbow motor alone and for both motors: the linear model against a control step of the full physics; the gain and Riccati equations; the closed loop | the linear model is off by 4·10⁻⁸; residuals 7·10⁻¹⁷ and 9·10⁻¹³; 10 s of the closed loop shrink any state 10⁸-fold |
| LQR handover, elbow motor | Region rule: 299 of 300 states spread through the measured region are balanced by the LQR alone. Look-ahead rule: of 400 states near the top (both arms within 15°, turning at up to 1 rad/s), the LQR takes over in exactly the 46 that its look-ahead says it catches, only 8 of them inside the region, and balances all 46 without letting go. Away from the top the motors get the policy's actions, bit for bit as without handover |
| Export, for a policy with both motors and one with the elbow alone and the LQR | ONNX file: decodes to the expected graph; every weight and bias is the float32 of the policy's; run in float32 on 64 states each (79 observation values at the normaliser's clip), it gives the policy's actions and values to 2·10⁻⁷. JSON file: parses strictly; every parameter (by PyTorch name and shape), the normaliser, the LQR and the 8 worked examples read back bit for bit |
| Determinism | 3 full updates (rollouts, GAE, epochs): bit-identical networks with 1 and with 5 threads |
| Watching a training run, as `learning_check.cpp` does | the observer sees the policy after each of 6 updates, in order, and can stop the run; testing the policy every time leaves the trained network bit-identical |

## What changed from the prototype

| | `sim1.cpp` (prototype) | This simulator |
|---|---|---|
| Output | None (computes 5 s of motion and exits) | Real-time 3D graphics, readouts, charts, interaction |
| Bodies | Point masses on weightless rods | Real rods and balls with their mass distribution; with weightless rods and point-like balls the engine reproduces the prototype exactly |
| Integrator | Semi-implicit Euler, 1st order; 17 % energy error in 60 s | RK4, 4th order; ~10⁻¹⁰ energy error in 60 s |
| Losses | None | Bearing friction, air drag on balls and rods, with energy accounting |
| Timing | A fixed 5000 steps | Real time, adjustable from 0.05× to 4× |
| Portability | Uses `M_PI` (not standard C++) | Standard C++17 physics engine; the GUI builds with g++ or MSVC |
| Checks | None | Test suite against analytical results |
| Control | None | Motors in both bearings, driven by a PPO agent trained from scratch |

## Files

| File | Contents |
|---|---|
| `pendulum_physics.hpp` | The physics engine: portable, header-only C++17, standard library only |
| `pendulum_sim.cpp` | The Windows application's entry point (Win32 + Direct3D 11 + Direct2D + DirectWrite); the application itself is in `app/` |
| `app/common.hpp`, `app/app.hpp` | What the application's parts share (utilities, theme, presets, sliders, the rig's shapes), and the application class |
| `app/*.cpp` | The application, a part a file: `startup`, `window` (messages), `loop` (the main loop and stepping), `chaos` (the Poincaré section and the chaos copies), `rewind`, `params` (parameters, undo, theme, text size), `share` (set-ups, settings, CSV, pictures), `gif`, `map` (with `map_shader.hpp`), `agent`, `drop` and `drop_charts` (the ball drop), `bench`, `bench_board`, `bench_panel` and `bench_view` (the hardware bench), `lab`, `lab_sheet`, `lab_symbols`, `lab_modules`, `lab_displays`, `lab_controls` (keys, knobs, motors and remote controls under the mouse), `lab_cards` (memory cards and the files on them), `lab_side`, `lab_panel`, `lab_scope`, `lab_text` and `lab_pen` (the circuit lab), `lab_programs` (files for its computers), `lab_camera` (what cameras see, and the windows of programs), `lab_network` (neural networks at work), `lab_wifi` (the router, and what is said through the air), `lab_browser` (your browser as a guest of the lab's network), `lab_tools` (the Arduino IDE's compiler), `lab_python` and `lab_python_side` (real Python, and what it finds there), `child` (programs that this one starts), `draw` (drawing primitives), `view3d`, `overlays`, `charts`, `panel`, `input` |
| `viewport3d.hpp` | The 3D view's renderer (Direct3D 11): the camera, meshes, shaders, soft shadows, the grid and lines |
| `physics_tests.cpp` | The physics validation suite |
| `reality_check.cpp` | Compares the default physics with real pendulums (see [How close to real pendulums?](#how-close-to-real-pendulums)) |
| `reference/` | The recorded motion of a real double pendulum that `reality_check.cpp` uses, by K. Kaheman et al., with its MIT licence; in `chip/`, the programs with which the simulated ATmega328P is checked; in `python/`, programs and what the real Python, NumPy, Pillow, OpenCV, requests and others print for them; in `sketches/`, programs in C++ and what they print when g++ has compiled them; in `networks/`, small networks with onnxruntime's answers, and how the ready circuits' own networks were trained |
| `ball_drop.hpp` | Balls of different elastic force falling on smooth asphalt: the bounce, the balls and where their numbers come from; portable and header-only too |
| `drop_test.cpp` | Drops balls of different elastic force and compares the bounces with measurements (see [Balls on perfectly smooth asphalt](#balls-on-perfectly-smooth-asphalt)) |
| `hw/*.hpp` | The hardware bench's parts and what they do, header-only C++17 with the standard library only: `parts` (the catalogue), `bench` (parts, wires and the program, also as text), `rig` (the bench in numbers), `simulate` (motors, drivers, supplies, the computer's timing), `control` (the program), `review` (what is wrong, and how to fix it) |
| `hardware_tests.cpp` | The checks of the simulated hardware (see [Hardware against its data sheets](#hardware-against-its-data-sheets)) |
| `circuit/*` | What the circuit lab runs on, C++17 with the standard library only: `engine`, `matrix`, `device` and `curves` (the equations and how they are solved), `devices`, `semiconductors` and `chips` (the parts), `field` (coils, wires and fields from their shape), `boards` (the mini-computers), `script`, `machine`, `python`, `sketch`, `library`, `gadgets`, `generators`, `helpers`, `extras` and `patterns` (their programs), `files` and `filing` (their files, and what Linux has), `tasks` and `esp` (an ESP32's two cores, its sleep and its own functions), `runner`, `avr`, `avr_ports` and `elf` (machine code), `outside` (programs that run by themselves), `arrays`, `numpy` and `algebra` (NumPy), `pictures`, `packed` and `pillow` (picture files, Pillow), `vision_*` (OpenCV), `windows` (what programs open), `camera` and `camera_python`, `air`, `air_router` and `air_python` (what goes through the air, the router's services, and how programs get at both), `network_*` (neural networks: reading, computing and showing them), `minds` (those that a program has), `models` (the ready circuits' own), `pendulum` and `winding` (the double pendulum with its motors), `parts` (the catalogue), `sheet` (the drawing, also as text), `live` (a sheet that is switched on), `analysis` (response, sweep, noise, spectrum), `review` (what is wrong, and how to mend it), `spice` (the netlist), `examples`, `units`; `bus`, `ports`, `serial`, `spi` and `bytes` (the ports of the computers), `modules`, `signals`, `letters` (the chip and the glass of text displays) and `kit` (the modules and displays), `controls` and `steppers` (what hands work, stepper motors and their drivers), `cards`, `card`, `volume` and `card_python` (a memory card, the controller in it, its file system, and how programs get at it), `infrared`, `remotes` and `infrared_python` (the languages of remote controls, a remote control and its receiver, and how programs get at them), `targets` (a computer that others call over I²C), `linux` (what a Raspberry Pi has around its programs: processes, pipes, signals, the terminal), `shelf` (their catalogue), `buses` (reads what went over a bus), `canvas` and `font` (pictures), `books_*` (the libraries for the programs; `books_linux` and `books_tools` are the shell and the commands of Linux) |
| `circuit_tests.cpp`, `circuit_tests_programs.hpp`, `circuit_tests_modules.hpp`, `circuit_tests_signals.hpp`, `circuit_tests_boards.hpp`, `circuit_tests_software.hpp`, `circuit_tests_pictures.hpp`, `circuit_tests_networks.hpp`, `circuit_tests_wifi.hpp`, `circuit_tests_tasks.hpp`, `circuit_tests_controls.hpp`, `circuit_tests_light.hpp`, `circuit_tests_letters.hpp`, `circuit_tests_cards.hpp`, `circuit_tests_infrared.hpp`, `circuit_tests_called.hpp`, `circuit_tests_changes.hpp`, `circuit_tests_linux.hpp` | The checks of the circuit lab: programs for its computers with what the real ones print, the buses with the modules and displays, what the boards can do by themselves, machine code, files and programs that run outside the lab, cameras and pictures, neural networks, Wi-Fi, an ESP32's tasks and sleep, keys, knobs and stepper motors, RGB LEDs, text displays with 16 pins, memory cards, remote controls, computers that call each other, changes while a program talks, and Linux at a Raspberry Pi's prompt (see [Circuits against the laws of electricity](#circuits-against-the-laws-of-electricity)) |
| `app_tests.cpp`, `smoke_test.ps1` | The checks of the simulator program itself, and a test that starts and closes it (see [Checks of the simulator itself](#checks-of-the-simulator-itself)) |
| `.github/workflows/checks.yml` | Builds and runs every check on GitHub, with Visual Studio and g++ |
| `rl/*.hpp` | PPO from scratch, header-only C++17 with the standard library only: `config`, `networks`, `normalize`, `buffer`, `rollout`, `ppo`, `evaluate`, `train` (the skeleton's modules), plus `nn`, `env`, `task`, `parallel`, `checkpoint`, `lqr` (the LQR handover) and `export` (the ONNX and JSON files) |
| `ppo_train.cpp` | The trainer, evaluator and exporter (console) |
| `rl_tests.cpp` | The PPO checks |
| `learning_check.cpp` | Checks whether an agent really learned to balance, and whether it cheats on its reward (see [Does it really learn, or does it cheat?](#does-it-really-learn-or-does-it-cheat)) |
| `check_export.py` | Checks exported files with NumPy, onnxruntime and PyTorch; an example of using them from Python |
| `policy.ckpt` | The trained agent that agent mode runs (`policy_log.csv`: its training log) |
| `policy.onnx`, `policy.json` | The trained agent, exported for other programs (`ppo_train export policy.ckpt`) |
| `runs/` | The two extra training seeds of the results (`seed2.ckpt`, `seed3.ckpt`), the agent for half-strength motors (`half_motors.ckpt`), the one that copes with heavier balls and delays (`robust.ckpt`), two acrobot runs without the LQR (`acrobot.ckpt`, `acrobot_curriculum.ckpt`) and three with it (`acrobot_lqr.ckpt` and `acrobot_lqr_g995.ckpt` with the region rule, `acrobot_lookahead.ckpt` with the look-ahead), each with its log, and the best acrobot exported (`acrobot_lqr_g995.onnx`, `acrobot_lqr_g995.json`) |
| `build.bat` | Build script (g++ or Visual Studio) |
| `DoublePendulum.exe`, `ppo_train.exe`, `physics_tests.exe`, `hardware_tests.exe`, `circuit_tests.exe`, `rl_tests.exe`, `reality_check.exe`, `drop_test.exe`, `learning_check.exe` | Ready-built programs |
| `sim1.cpp` | The original prototype, unchanged |
| `New Text Document.txt` | The Python skeleton of the PPO modules that `rl/` implements |

The physics engine, the simulated hardware, the circuits and the PPO code have no Windows dependencies, so they can be
reused in a console program or with any other graphics library.

### The 3D view

The world follows Blender's conventions: metres, Z up, and the front view (numpad 1) looking along +Y, so the arms
swing across the view as in the 2D picture of a double pendulum. Arm 1 swings just in front of its bearing block,
and arm 2 swings in front of arm 1, on an axle out of ball 1. This is how real double pendulums let the arms pass
each other, and in 3D it can be seen. The arms and balls are drawn at their real sizes; only very thin rods and
small balls are drawn thicker, so that they stay a few pixels wide. The stand (base plate, post and bearing block)
is not part of the physics: it is sized to suit the pendulum.

`viewport3d.hpp` draws the scene with Direct3D 11, then Direct2D draws the panel, the charts and the text over it
on the same device. Its shaders are compiled when the program starts (`d3dcompiler_47.dll`, part of Windows).
The metal parts reflect a photo studio that the shader makes up from the direction alone: a dark grey floor, light
walls that meet it at the horizon, a large softbox where the key light is, a tall strip light and a dim panel.
Polished steel shows it sharply and brushed aluminium blurred: the blur follows each material's roughness, and how
much a rough surface reflects comes from Karis's fit of the split-sum integral, as in physically based real-time
renderers. Painted parts (the stand and the paint on the balls) are lit as in Blender's solid view, by the key light
that casts the shadows, a fill light that follows the view and light from the sky, with a faint gloss of the
studio. Where a surface turns a lot within a pixel, as on small balls and thin rods, its reflection is blurred to
match, so highlights do not sparkle as the pendulum moves. The objects get Blender-like dark outlines (inverted
hulls), and an orange one for the arm being dragged. Their shadows, on the floor and on each other, are worked out
per pixel from capsules that stand in for the parts, with a penumbra that widens with the distance from the part. The grid is drawn per pixel in one full-screen pass, with lines every
10 m, 1 m, 10 cm and 1 cm that fade in as you zoom close enough to see them. Lines (the trail, the reach arcs,
the torque arcs) are antialiased screen-space strips. The image is drawn with 4× multisampling where the graphics
card supports it.

If the 3D renderer cannot be started (for example if `d3dcompiler_47.dll` is missing), the window says why and
everything else keeps working.

## Assumptions and limits

* Rigid arms and bearings: no flexing, no play. (On the hardware bench the motors' gears have both; what is left out
  there is under [Hardware against its data sheets](#hardware-against-its-data-sheets).)
* Bearing friction is viscous (proportional to speed), with one coefficient for both bearings. Real ball bearings
  also have a small constant friction torque, which would eventually stop the swing completely.
* The drag coefficients are constant, and those of a steady stream at Reynolds numbers of about 10³–2·10⁵, i.e.
  normal swinging speeds. A ball swinging to and fro has about a third more (see
  [How close to real pendulums?](#how-close-to-real-pendulums)), and slow, thin parts have more as well.
* Air buoyancy and the air carried along by the balls are ignored. Air is about 1/6400 as dense as steel.

## Performance

The physics takes about 0.03 ms per frame. Drawing runs at the display's refresh rate, and most of a frame's work
is drawing the panel, the charts and the labels with Direct2D. So the program keeps what changes seldom:

* The side panel, the labels and controls over the 3D view, and the charts' grids and labels are recorded as lists
  of drawing calls, and what each list draws is kept in a bitmap. While a frame's list is the same as the last
  one's, the bitmap is shown, with only the readouts that change all the time drawn over it. A list that changes
  every frame (a slider being dragged, the view turning) is drawn directly instead.
* The charts' curves are kept tessellated on the graphics card (Direct2D 1.2 geometry realizations; before Windows
  8.1 they are drawn afresh). The energy chart's curves are made again about once a second and moved along as the
  chart scrolls, and the configuration path is kept in stretches of 64 points; only the newest samples are
  tessellated every frame.
* The motion blur's and the ghosts' copies (up to a few hundred parts) are drawn with instancing, a couple of draw
  calls a frame. The blur costs no measurable CPU time and about 2 % more of the graphics card.

Frames look as they did before. Compared pixel by pixel with the earlier build at the same moments, the panel, the
labels and the 3D view differ by at most 1 level in 255 (rounding). The curves differ only in the antialiasing of
some edge pixels, where the balance curve's dashes start, and where the configuration path's stretches join.

On a mid-range laptop (i5-1135G7, with its integrated graphics, on mains power), with the energy chart full, the
simulator uses about 46 % of one core: 7.7 ms per frame, down from 11.1 ms. Agent mode uses about 40 % (from about
60 %), and focus mode about 23 % (from about 33 %). The graphics card is about 21 % busy (27 % in focus mode),
mostly drawing the 3D view. When the simulation is paused and nothing on screen is changing, the program waits for
input and uses no CPU. In agent mode, the policy's network runs 50 times per simulated second; each run takes a few
microseconds. The hardware bench costs about as much as the pendulum's view: its simulation, 4000 steps for each second,
takes about 0.5 ms of a frame. The circuit lab costs about as much as well: what stays as it is on its sheet is kept as
a picture too, the steps of its simulation are only as short as the circuit needs, and a fast circuit runs in slow motion.

A neural network on one of the lab's boards is computed beside the window, by at most half of this computer's processors
and four numbers at a time (SSE2). MobileNet takes about 35 ms on the laptop above, and about 50 ms with 8 bits. When the
result reaches the program does not depend on that: it comes when the board would have it, so a program does the same on
every computer. The circuit goes on up to that moment, and then waits if this computer is not ready yet: a Raspberry Pi 5
that puts picture after picture through MobileNet runs at 0.44 of real time. The window never waits; its frames take
1 ms on average meanwhile, and 10 ms at most.

A profiling build shows where a frame's time goes:

```bat
g++ -std=c++17 -O2 -msse2 -mfpmath=sse -mwindows -static -DDP_PROFILE pendulum_sim.cpp app\*.cpp circuit\*.cpp -o DP_profile.exe -ld2d1 -ldwrite -ld3d11 -ldxgi -lshell32 -lole32 -lcomdlg32 -lwindowscodecs -lgdi32 -lws2_32
```

Every 600 frames it adds a report to `dp_profile.txt` in the temp folder. The report gives:

* the main thread's time in each part of a frame: the 3D view, its overlay, each chart, the panel, presenting;
* the text layouts, shapes and paths made;
* the CPU time of the program's other threads, mostly the graphics driver's.

Training runs at about 11 500 environment steps per second on 8 threads (i5-1135G7); each of those steps is 10 RK4
steps of the physics. One PPO update (4096 steps, then 10 epochs over them) takes about 0.36 s. Evaluation needs
no learning and is much faster: `ppo_train eval` runs 1000 ten-second episodes in about 1.2 s.
