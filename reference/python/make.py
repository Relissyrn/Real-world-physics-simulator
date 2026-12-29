"""Runs the programs of this folder in the real Python and keeps what they print, for the checks of the circuit lab.

circuit_tests.exe runs the same programs on a simulated Raspberry Pi, whose Python, numpy, Pillow, OpenCV, Jinja2, requests
and websockets are the lab's own, and compares: words and whole numbers must be the same, other numbers the same to one part
in 5,000.

Made with Python 3.11.9, numpy 2.4.2, Pillow 12.2.0, OpenCV 5.0.0, Jinja2 3.1.6, MarkupSafe 3.0.3, requests 2.32.5 and
websockets 17.3:  python make.py [names]
What the lab does as OpenCV 4 does it, and OpenCV 5 in another way, is not in these programs. Those that begin with network_
speak only with themselves (127.0.0.1).
"""
import glob, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
names = sys.argv[1:] or [os.path.basename(p)[:-3] for p in glob.glob(HERE + "/*.py") if os.path.basename(p) != "make.py"]
running = {}
for name in sorted(names):
    folder = tempfile.TemporaryDirectory()
    running[name] = folder, subprocess.Popen([sys.executable, os.path.join(HERE, name + ".py")], cwd=folder.name, env=dict(os.environ, PYTHONUTF8="1"), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
for name, (folder, run) in running.items():
    said, wrong = run.communicate()
    said = said.replace(b"\r\n", b"\n")
    with open(os.path.join(HERE, name + ".txt"), "wb") as f:
        f.write(said)
    print(f"{name}: {said.count(bytes([10]))} lines" + (", and it has failed:\n" + wrong.decode(errors="replace")[-600:] if run.returncode else ""))
    folder.cleanup()
