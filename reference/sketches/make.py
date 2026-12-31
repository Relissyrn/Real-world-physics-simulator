"""Compiles the sketches of this folder with a real compiler and keeps what they print, for the checks of the circuit lab.

circuit_tests.exe has them translated by the lab, runs them on a simulated ESP32 and compares: every line must be the same.

Made with g++ 15.1.0 for a computer of 32 bits, whose types are as large as those of an ESP32:  python make.py [names]
"""
import concurrent.futures, glob, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def made(name):
    with tempfile.TemporaryDirectory() as folder:
        with open(os.path.join(folder, "all.cpp"), "w") as f:
            f.write('#include "Arduino.h"\n#line 1 "%s.ino"\n' % name + open(os.path.join(HERE, name + ".ino")).read() + "\nint main() { setup(); }\n")
        program = os.path.join(folder, "all.exe")
        subprocess.run(["g++", "-std=gnu++20", "-O1", "-w", "-static", "-I", HERE, os.path.join(folder, "all.cpp"), "-o", program], check=True)
        said = subprocess.run([program], stdout=subprocess.PIPE, check=True).stdout.replace(b"\r", b"")
    with open(os.path.join(HERE, name + ".txt"), "wb") as f:
        f.write(said)
    return f"{name}: {said.count(bytes([10]))} lines"


names = sys.argv[1:] or [os.path.basename(p)[:-4] for p in sorted(glob.glob(HERE + "/*.ino"))]
with concurrent.futures.ThreadPoolExecutor(2) as all_of_them:
    for line in all_of_them.map(made, names):
        print(line)
