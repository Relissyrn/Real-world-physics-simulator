// =============================================================================
//  circuit/books_controls.cpp  -  keypads, knobs that turn, and stepper motors
// =============================================================================
//  For sketches: Keypad.h, Encoder.h, RotaryEncoder.h, ESP32Encoder.h, Stepper.h,
//  AccelStepper.h and MultiStepper.h. For a Raspberry Pi: pad4pi, adafruit_matrixkeypad
//  and RpiMotorLib; what gpiozero has for it is in books_zero.cpp. For MicroPython:
//  rotary_irq_esp and rotary_irq_rp2.
//
//  A sketch asks most of these again and again in loop(). Where nothing is to be done,
//  the question takes as long as it does on a real board: sleep() stands for that.
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

constexpr int           kHere = Book::Sketch;
const std::vector<Book> kBooks = {
    // ---- Arduino: keys in rows and columns
    {"Keypad.h", kHere, R"py(
import _wires, time
from _sketch import UNO
IDLE, PRESSED, HOLD, RELEASED = 0, 1, 2, 3
class Key:
    def __init__(self):
        self.kchar, self.kcode, self.kstate, self.stateChanged, self.since = 0, -1, IDLE, False, 0
class Keypad:
    def __init__(self, keys, rows, cols, r, c):
        self.names, self.rows, self.cols = keys, list(rows[:r]), list(cols[:c])
        self.debounce, self.long, self.last = 10, 500, 0
        self.fn, self.alone = None, False
        self.key = [Key() for k in range(10)]
    def begin(self, keys):
        self.names = keys
        self.last = 0
    def name(self, r, c):
        row = self.names[r]
        return self.names[r * len(self.cols) + c] if isinstance(row, int) else row[c]
    # Pulls one column after the other low, and looks which rows follow.
    def scan(self):
        for p in self.rows:
            _wires.input(p, 1)
        down = []
        for c, p in enumerate(self.cols):
            _wires.output(p, 0)
            for r, q in enumerate(self.rows):
                if not _wires.level(q):
                    down.append((r * len(self.cols) + c, self.name(r, c)))
            _wires.output(p, 1)
            _wires.input(p, 0)
        down.sort()
        return down
    def turn(self, k, state):
        self.key[k].kstate, self.key[k].stateChanged = state, True
        if self.fn is not None and (k == 0 or not self.alone):
            self.fn(self.key[k].kchar)
    def follow(self, k, closed, now):
        key = self.key[k]
        key.stateChanged = False
        if key.kstate == IDLE:
            if closed:
                key.since = now
                self.turn(k, PRESSED)
        elif key.kstate == RELEASED:
            self.turn(k, IDLE)
        elif not closed:
            self.turn(k, RELEASED)
        elif key.kstate == PRESSED and now - key.since > self.long:
            self.turn(k, HOLD)
    def getKeys(self):
        now = time.ticks_ms()
        if now - self.last <= self.debounce:
            time.sleep(8e-6 if UNO else 2e-6)
            return False
        down = self.scan()
        self.last = time.ticks_ms()
        codes = [code for code, name in down]
        for k, key in enumerate(self.key):
            if key.kstate == IDLE:
                key.kchar, key.kcode, key.stateChanged = 0, -1, False
            else:
                self.follow(k, key.kcode in codes, now)
        known = [key.kcode for key in self.key]
        for code, name in down:
            if code not in known and -1 in known:  # (more than ten at once are too many for it)
                k = known.index(-1)
                self.key[k].kchar, self.key[k].kcode, known[k] = name, code, code
                self.follow(k, True, now)
        for key in self.key:
            if key.stateChanged:
                return True
        return False
    def getKey(self):
        self.alone = True
        if self.getKeys() and self.key[0].stateChanged and self.key[0].kstate == PRESSED:
            return self.key[0].kchar
        self.alone = False
        return 0
    def waitForKey(self):
        while True:
            k = self.getKey()
            if k:
                return k
            time.sleep(0.0005)
    def getState(self):
        return self.key[0].kstate
    def keyStateChanged(self):
        return self.key[0].stateChanged
    def isPressed(self, c):
        for key in self.key:
            if key.kchar == c and key.kstate == PRESSED and key.stateChanged:
                return True
        return False
    def findInList(self, c):
        for k, key in enumerate(self.key):
            if key.kchar == c:
                return k
        return -1
    def numKeys(self):
        return 10
    def setHoldTime(self, ms):
        self.long = ms
    def setDebounceTime(self, ms):
        self.debounce = max(ms, 1)
    def addEventListener(self, fn):
        self.fn = fn
)py", R"h(
#define LIST_MAX 10
#define OPEN LOW
#define CLOSED HIGH
#define makeKeymap(x) (x)
typedef char KeypadEvent;
enum KeyState { IDLE, PRESSED, HOLD, RELEASED };
const char NO_KEY = '\0';
class Key {
public:
  char kchar;
  int kcode;
  KeyState kstate;
  boolean stateChanged;
};
class Keypad {
public:
  Keypad(auto userKeymap, byte* row, byte* col, byte numRows, byte numCols);
  Key key[LIST_MAX];
  void begin(auto userKeymap);
  char getKey();
  bool getKeys();
  KeyState getState();
  bool isPressed(char keyChar);
  int findInList(char keyChar);
  char waitForKey();
  bool keyStateChanged();
  byte numKeys();
  void setDebounceTime(unsigned int ms);
  void setHoldTime(unsigned int ms);
  void addEventListener(void (*listener)(char));
};
)h"},
    // ---- Arduino: knobs that turn without end
    {"Encoder.h", kHere, R"py(
import _wires, time
from _machine import Pin
from _sketch import UNO
# By the levels of pin 2 and pin 1 now (8, 4) and before (2, 1). Two at once are an edge that was missed.
MOVES = (0, 1, -1, 2, -1, 0, -2, 1, 1, -2, 0, -1, 2, -1, 1, 0)
class Encoder:
    def __init__(self, a, b):
        self.a, self.b = _wires.number(a), _wires.number(b)
        self.n = heard = 0
        pins = [Pin(self.a, Pin.IN, Pin.PULL_UP), Pin(self.b, Pin.IN, Pin.PULL_UP)]
        time.sleep(0.002)
        self.was = _wires.level(self.a) | _wires.level(self.b) << 1
        for p, number in zip(pins, (self.a, self.b)):
            if not UNO or number in (2, 3):  # (no other pin of an Uno can interrupt a program)
                p.irq(self.moved, Pin.IRQ_RISING | Pin.IRQ_FALLING)
                heard += 1
        self.asks = heard < 2
    def moved(self, pin=None):
        now = _wires.level(self.a) | _wires.level(self.b) << 1
        self.n += MOVES[now << 2 | self.was]
        self.was = now
    def read(self):
        if self.asks:
            self.moved()
        return self.n
    def readAndReset(self):
        n = self.read()
        self.n -= n
        return n
    def write(self, n):
        if self.asks:
            self.moved()
        self.n = n
)py", R"h(
class Encoder {
public:
  Encoder(uint8_t pin1, uint8_t pin2);
  int32_t read();
  int32_t readAndReset();
  void write(int32_t p);
};
)h"},
    {"RotaryEncoder.h", kHere, R"py(
import _wires, time
# By the levels of pin 2 and pin 1 before (8, 4) and now (2, 1)
MOVES = (0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0)
FOUR3, FOUR0, TWO03 = 1, 2, 3
class RotaryEncoder:
    def __init__(self, a, b, mode=FOUR0):
        self.a, self.b, self.mode = a, b, mode
        self.n = self.at = self.told = 0
        self.when = self.before = 0
        _wires.input(a, 1)
        _wires.input(b, 1)
        self.was = _wires.level(a) | _wires.level(b) << 1
    def tick(self, a=None, b=None):
        now = _wires.level(self.a) | _wires.level(self.b) << 1 if a is None else (1 if a else 0) | (2 if b else 0)
        if now == self.was:
            return
        self.n += MOVES[self.was << 2 | now]
        self.was = now
        if now == 3 and self.mode != FOUR0 or now == 0 and self.mode != FOUR3:
            self.at = self.n >> (1 if self.mode == TWO03 else 2)
            self.before, self.when = self.when, time.ticks_ms()
    def getPosition(self):
        return self.at
    def getDirection(self):
        d = (self.at > self.told) - (self.at < self.told)
        self.told = self.at
        return d
    def setPosition(self, n):
        shift = 1 if self.mode == TWO03 else 2
        self.n = (n << shift) | (self.n & ((1 << shift) - 1))
        self.at = self.told = n
    def getMillisBetweenRotations(self):
        return self.when - self.before
    def getRPM(self):
        ms = max(self.when - self.before, time.ticks_ms() - self.when)
        return 60000 // (20 * ms) if ms > 0 else 0
)py", R"h(
class RotaryEncoder {
public:
  enum class Direction { NOROTATION = 0, CLOCKWISE = 1, COUNTERCLOCKWISE = -1 };
  enum class LatchMode { FOUR3 = 1, FOUR0 = 2, TWO03 = 3 };
  RotaryEncoder(int pin1, int pin2, LatchMode mode = LatchMode::FOUR0);
  long getPosition();
  Direction getDirection();
  void setPosition(long newPosition);
  void tick();
  void tick(int sig1, int sig2);
  unsigned long getMillisBetweenRotations();
  unsigned long getRPM();
};
)h"},
    // (A counter in the chip follows the pins: the program itself need not do anything.)
    {"ESP32Encoder.h", kHere, R"py(
import _wires
from _machine import Pin
class ESP32Encoder:
    useInternalWeakPullResistors = 1
    def __init__(self, always=False, fn=None, arg=None):
        self.n, self.pins, self.runs = 0, None, False
    def attach(self, a, b, edges):
        if self.pins:
            raise RuntimeError("this encoder has its pins already: detach() comes first")
        pull = {0: Pin.PULL_UP, 1: Pin.PULL_DOWN}.get(ESP32Encoder.useInternalWeakPullResistors)
        self.a, self.b = a, b
        self.pins = [Pin(p, Pin.IN, pull) for p in (a, b)]
        self.runs = True
        self.pins[0].irq(self.first, Pin.IRQ_FALLING if edges == 1 else Pin.IRQ_RISING | Pin.IRQ_FALLING)
        if edges == 4:
            self.pins[1].irq(self.second, Pin.IRQ_RISING | Pin.IRQ_FALLING)
    def first(self, pin):
        if self.runs:
            self.n += 1 if _wires.level(self.a) == _wires.level(self.b) else -1
    def second(self, pin):
        if self.runs:
            self.n += 1 if _wires.level(self.a) != _wires.level(self.b) else -1
    def attachHalfQuad(self, a, b):
        self.attach(a, b, 2)
    def attachFullQuad(self, a, b):
        self.attach(a, b, 4)
    def attachSingleEdge(self, a, b):
        self.attach(a, b, 1)
    def detach(self):
        for p in self.pins or ():
            p.irq(None)
        self.pins, self.runs = None, False
    def isAttached(self):
        return self.pins is not None
    def getCount(self):
        return self.n
    def setCount(self, n):
        self.n = n
    def clearCount(self):
        self.n = 0
        return 0
    def pauseCount(self):
        self.runs = False
        return 0
    def resumeCount(self):
        self.runs = True
        return 0
    def setFilter(self, n):
        pass
)py", R"h(
enum class puType { up, down, none };
const int UP = 0;
const int DOWN = 1;
const int NONE = 2;
class ESP32Encoder {
public:
  ESP32Encoder(bool always_interrupt = false);
  static puType useInternalWeakPullResistors;
  void attachHalfQuad(int aPintNumber, int bPinNumber);
  void attachFullQuad(int aPintNumber, int bPinNumber);
  void attachSingleEdge(int aPintNumber, int bPinNumber);
  void detach();
  bool isAttached();
  int64_t getCount();
  void setCount(int64_t value);
  int64_t clearCount();
  int64_t pauseCount();
  int64_t resumeCount();
  void setFilter(uint16_t value);
};
)h"},
    // ---- Arduino: stepper motors
    {"Stepper.h", kHere, R"py(
import _wires, time
from _sketch import UNO
# What the pins do at each step, the first of them on the left
TWO = ((0, 1), (1, 1), (1, 0), (0, 0))
FOUR = ((1, 0, 1, 0), (0, 1, 1, 0), (0, 1, 0, 1), (1, 0, 0, 1))
FIVE = ((0, 1, 1, 0, 1), (0, 1, 0, 0, 1), (0, 1, 0, 1, 1), (0, 1, 0, 1, 0), (1, 1, 0, 1, 0), (1, 0, 0, 1, 0), (1, 0, 1, 1, 0), (1, 0, 1, 0, 0), (1, 0, 1, 0, 1), (0, 0, 1, 0, 1))
class Stepper:
    def __init__(self, steps, *pins):
        self.steps, self.pins, self.table = steps, pins, {2: TWO, 4: FOUR, 5: FIVE}[len(pins)]
        self.at, self.pause, self.last = 0, 0, 0
        for p in pins:
            _wires.output(p, 0)
    def setSpeed(self, rpm):
        self.pause = 60000000 // self.steps // rpm if rpm > 0 else 4294967295
    def step(self, n):
        for k in range(abs(n)):
            wait = self.last + self.pause - time.ticks_us()
            if wait > 0:
                time.sleep((wait + 3 & ~3 if UNO else wait) * 1e-6)
            self.last = time.ticks_us()
            self.at = (self.at + (1 if n > 0 else -1)) % self.steps
            for p, level in zip(self.pins, self.table[self.at % len(self.table)]):
                _wires.output(p, level)
    def version(self):
        return 5
)py", R"h(
class Stepper {
public:
  Stepper(int number_of_steps, int motor_pin_1, int motor_pin_2);
  Stepper(int number_of_steps, int motor_pin_1, int motor_pin_2, int motor_pin_3, int motor_pin_4);
  Stepper(int number_of_steps, int motor_pin_1, int motor_pin_2, int motor_pin_3, int motor_pin_4, int motor_pin_5);
  void setSpeed(long whatSpeed);
  void step(int number_of_steps);
  int version();
};
)h"},
    {"AccelStepper.h", kHere, R"py(
import _wires, math, time
from _sketch import UNO
# Which pins are high at each step (1: the first one, 2, 4, 8), by the number that stands for the kind of motor
ORDER = {2: (2, 3, 1, 0), 3: (1, 2, 4), 4: (5, 6, 10, 9), 6: (1, 3, 2, 6, 4, 5), 8: (1, 5, 4, 6, 2, 10, 8, 9)}
LOOK = 2e-5 if UNO else 5e-6  # s: what a look at the time takes, when there is no step to do
class AccelStepper:
    def __init__(self, kind=4, a=2, b=3, c=4, d=5, enable=True):
        self.at = self.goal = self.n = self.wait = self.last = 0
        self.v, self.top, self.a, self.way = 0.0, 1.0, 1.0, -1
        self.first, self.least = 0.676 * math.sqrt(2.0) * 1e6, 1e6
        self.between = self.first
        self.width, self.off, self.flip = 1, None, [False] * 5
        self.calls = None if isinstance(kind, int) else (kind, a)
        self.kind = 0 if self.calls else kind
        self.pins = {0: (), 1: (a, b), 2: (a, b), 3: (a, b, c), 6: (a, b, c)}.get(self.kind, (a, b, c, d))
        if enable and self.pins:
            self.enableOutputs()
    # ---- Where to, and how fast
    def moveTo(self, goal):
        if goal != self.goal:
            self.goal = goal
            self.think()
    def move(self, n):
        self.moveTo(self.at + n)
    def setMaxSpeed(self, v):
        v = abs(v)
        if v != self.top:
            self.top, self.least = v, 1e6 / v if v else math.inf
            if self.n > 0:
                self.n = int(self.v * self.v / (2.0 * self.a))
                self.think()
    def maxSpeed(self):
        return self.top
    def setAcceleration(self, a):
        a = abs(a)
        if a and a != self.a:
            self.n = int(self.n * self.a / a)
            self.first = 0.676 * math.sqrt(2.0 / a) * 1e6
            self.a = a
            self.think()
    def acceleration(self):
        return self.a
    def setSpeed(self, v):
        v = max(-self.top, min(self.top, v))
        if v != self.v:
            self.wait = int(abs(1e6 / v)) if v else 0
            if v:
                self.way = 1 if v > 0 else -1
            self.v = v
    def speed(self):
        return self.v
    def distanceToGo(self):
        return self.goal - self.at
    def targetPosition(self):
        return self.goal
    def currentPosition(self):
        return self.at
    def setCurrentPosition(self, n):
        self.at = self.goal = n
        self.n = self.wait = 0
        self.v = 0.0
    def isRunning(self):
        return self.v != 0.0 or self.goal != self.at
    # David Austin's way ("Generate stepper-motor speed profiles in real time", 2005): each pause follows from the one before,
    # by its number since the start; numbers below 0 count the steps that are left to a stop.
    def think(self):
        far = self.goal - self.at
        brake = int(self.v * self.v / (2.0 * self.a))
        if far == 0 and brake <= 1:
            self.wait, self.v, self.n = 0, 0.0, 0
            return
        there = self.way if far == 0 else 1 if far > 0 else -1
        if self.n > 0 and (brake >= abs(far) or there != self.way):
            self.n = -brake
        elif self.n < 0 and brake < abs(far) and there == self.way:
            self.n = -self.n
        if self.n == 0:
            self.between, self.way = self.first, there
        else:
            self.between = max(self.between - 2.0 * self.between / (4.0 * self.n + 1.0), self.least)
        self.n += 1
        self.wait = int(self.between)
        self.v = self.way * 1e6 / self.between
    # ---- The steps themselves
    def go(self, waits):  # one step, if it is time for it
        if not self.wait:
            if not waits:
                time.sleep(LOOK)
            return False
        left = self.last + self.wait - time.ticks_us()
        if left > 0:
            if not waits and left * 1e-6 > LOOK:
                time.sleep(LOOK)
                return False
            time.sleep(left * 1e-6)
        self.last = time.ticks_us()
        self.at += self.way
        self.step(self.at)
        return True
    def step(self, n):
        if self.kind == 1:
            way = 2 if self.way > 0 else 0
            self.pinsTo(way)
            self.pinsTo(way | 1)
            time.sleep(self.width * 1e-6)
            self.pinsTo(way)
        elif self.kind:
            order = ORDER[self.kind]
            self.pinsTo(order[n % len(order)])
        else:
            self.calls[0 if self.way > 0 else 1]()
    def pinsTo(self, mask):
        for k, p in enumerate(self.pins):
            _wires.output(p, (mask >> k & 1) != self.flip[k])
    def runSpeed(self):
        return self.go(False)
    def run(self):
        if self.go(False):
            self.think()
        return self.v != 0.0 or self.goal != self.at
    def runToPosition(self):
        while self.v != 0.0 or self.goal != self.at:
            if self.go(True):
                self.think()
            elif not self.wait:
                raise RuntimeError("runToPosition() waits for ever: this motor has a goal, but no speed")
    def runToNewPosition(self, n):
        self.moveTo(n)
        self.runToPosition()
    def runSpeedToPosition(self):
        if self.goal == self.at:
            return False
        self.way = 1 if self.goal > self.at else -1
        return self.go(False)
    def stop(self):
        if self.v != 0.0:
            n = int(self.v * self.v / (2.0 * self.a)) + 1
            self.move(n if self.v > 0 else -n)
    # ---- The pins
    def setMinPulseWidth(self, us):
        self.width = us
    def setEnablePin(self, pin=255):
        self.off = None if pin == 255 else pin
        if self.off is not None:
            _wires.output(self.off, not self.flip[4])
    def setPinsInverted(self, a=False, b=False, c=False, d=None, e=False):
        self.flip = [b, a, False, False, c] if d is None else [a, b, c, d, e]  # (direction, step, enable) or (four pins, enable)
    def enableOutputs(self):
        for k, p in enumerate(self.pins):
            _wires.output(p, self.flip[k])
        if self.off is not None:
            _wires.output(self.off, not self.flip[4])
    def disableOutputs(self):
        if self.pins:
            self.pinsTo(0)
        if self.off is not None:
            _wires.output(self.off, self.flip[4])
)py", R"h(
class AccelStepper {
public:
  enum MotorInterfaceType { FUNCTION = 0, DRIVER = 1, FULL2WIRE = 2, FULL3WIRE = 3, FULL4WIRE = 4, HALF3WIRE = 6, HALF4WIRE = 8 };
  AccelStepper(uint8_t interface = 4, uint8_t pin1 = 2, uint8_t pin2 = 3, uint8_t pin3 = 4, uint8_t pin4 = 5, bool enable = true);
  AccelStepper(void (*forward)(), void (*backward)());
  void moveTo(long absolute);
  void move(long relative);
  boolean run();
  boolean runSpeed();
  void setMaxSpeed(float speed);
  float maxSpeed();
  void setAcceleration(float acceleration);
  float acceleration();
  void setSpeed(float speed);
  float speed();
  long distanceToGo();
  long targetPosition();
  long currentPosition();
  void setCurrentPosition(long position);
  void runToPosition();
  boolean runSpeedToPosition();
  void runToNewPosition(long position);
  void stop();
  void disableOutputs();
  void enableOutputs();
  void setMinPulseWidth(unsigned int minWidth);
  void setEnablePin(uint8_t enablePin = 0xff);
  void setPinsInverted(bool directionInvert = false, bool stepInvert = false, bool enableInvert = false);
  void setPinsInverted(bool pin1Invert, bool pin2Invert, bool pin3Invert, bool pin4Invert, bool enableInvert);
  bool isRunning();
};
)h"},
    {"MultiStepper.h", kHere, R"py(
import time
class MultiStepper:
    def __init__(self):
        self.all = []
    def addStepper(self, motor):
        if len(self.all) >= 10:
            return False
        self.all.append(motor)
        return True
    def moveTo(self, goals):  # each as fast as it takes to arrive together with the slowest
        longest = 0.0
        for motor, goal in zip(self.all, goals):
            longest = max(longest, abs(goal - motor.at) / motor.top)
        if longest > 0.0:
            for motor, goal in zip(self.all, goals):
                far = goal - motor.at
                motor.moveTo(goal)
                motor.setSpeed(far / longest)
    def run(self):
        busy = False
        for motor in self.all:
            if motor.goal != motor.at:
                motor.go(False)
                busy = True
        return busy
    def runSpeedToPosition(self):
        while self.run():
            pass
)py", R"h(
#include <AccelStepper.h>
class MultiStepper {
public:
  MultiStepper();
  boolean addStepper(AccelStepper& stepper);
  void moveTo(long* absolute);
  boolean run();
  void runSpeedToPosition();
};
)h"},
    // ---- Raspberry Pi
    {"pad4pi.rpi_gpio", Book::Pi, R"py(
import RPi.GPIO as GPIO
import time
DEFAULT_KEY_DELAY = 300
DEFAULT_DEBOUNCE_TIME = 10
DEFAULT_REPEAT_DELAY = 1.0
DEFAULT_REPEAT_RATE = 1.0
class KeypadFactory:
    def create_keypad(self, keypad=None, row_pins=None, col_pins=None, key_delay=DEFAULT_KEY_DELAY, repeat=False, repeat_delay=None, repeat_rate=None, gpio_mode=GPIO.BCM):
        if keypad is None:
            keypad = [[1, 2, 3], [4, 5, 6], [7, 8, 9], ["*", 0, "#"]]
        return Keypad(keypad, row_pins or [4, 14, 15, 17], col_pins or [18, 27, 22], key_delay, repeat, repeat_delay, repeat_rate, gpio_mode)
    def create_4_by_3_keypad(self):
        return self.create_keypad()
    def create_4_by_4_keypad(self):
        return self.create_keypad([[1, 2, 3, "A"], [4, 5, 6, "B"], [7, 8, 9, "C"], ["*", 0, "#", "D"]], [4, 14, 15, 17], [18, 27, 22, 23])
class Keypad:
    def __init__(self, keypad, row_pins, col_pins, key_delay=DEFAULT_KEY_DELAY, repeat=False, repeat_delay=None, repeat_rate=None, gpio_mode=GPIO.BCM):
        self._keypad, self._row_pins, self._col_pins = keypad, row_pins, col_pins
        self._key_delay, self._last, self._handlers, self._busy = key_delay, -1e9, [], False
        self._repeat, self._delay, self._rate = repeat, repeat_delay or DEFAULT_REPEAT_DELAY, repeat_rate or DEFAULT_REPEAT_RATE
        GPIO.setmode(gpio_mode)
        for p in col_pins:
            GPIO.setup(p, GPIO.OUT)
            GPIO.output(p, GPIO.LOW)
        for p in row_pins:
            GPIO.setup(p, GPIO.IN, pull_up_down=GPIO.PUD_UP)
            GPIO.add_event_detect(p, GPIO.FALLING, callback=self._row, bouncetime=DEFAULT_DEBOUNCE_TIME)
    def registerKeyPressHandler(self, handler):
        self._handlers.append(handler)
    def unregisterKeyPressHandler(self, handler):
        self._handlers.remove(handler)
    def clearKeyPressHandlers(self):
        self._handlers = []
    def _row(self, channel):
        if self._busy:  # (it moves the columns itself, and the rows follow)
            return
        time.sleep(0.005)
        now = 1000 * time.monotonic()
        key = self.getKey()
        if key is None or now < self._last + self._key_delay:
            return
        self._last = now
        for h in list(self._handlers):
            h(key)
        if self._repeat:
            time.sleep(self._delay)
            while self.getKey() == key:
                for h in list(self._handlers):
                    h(key)
                time.sleep(1.0 / self._rate)
    def getKey(self):  # all columns are low: the one whose rise lifts the row belongs to the key
        for r, p in enumerate(self._row_pins):
            if GPIO.input(p) == GPIO.LOW:
                self._busy, found = True, None
                for c, q in enumerate(self._col_pins):
                    GPIO.output(q, GPIO.HIGH)
                    time.sleep(0.00005)
                    if GPIO.input(p) == GPIO.HIGH:
                        found = self._keypad[r][c]
                    GPIO.output(q, GPIO.LOW)
                    if found is not None:
                        break
                time.sleep(0.0002)
                self._busy = False
                return found
        return None
    def cleanup(self):
        for p in self._row_pins:
            GPIO.remove_event_detect(p)
        GPIO.cleanup()
)py", nullptr},
    {"adafruit_matrixkeypad", Book::Pi, R"py(
from digitalio import Direction, Pull
class Matrix_Keypad:
    def __init__(self, row_pins, col_pins, keys):
        if len(keys) != len(row_pins):
            raise RuntimeError("Key name matrix doesn't match # of colums")
        for row in keys:
            if len(row) != len(col_pins):
                raise RuntimeError("Key name matrix doesn't match # of rows")
        self.row_pins, self.col_pins, self.keys = row_pins, col_pins, keys
    @property
    def pressed_keys(self):  # all of them that are down now
        pressed = []
        for p in list(self.row_pins) + list(self.col_pins):
            p.direction, p.pull = Direction.INPUT, Pull.UP
        for r, p in enumerate(self.row_pins):
            p.direction, p.value = Direction.OUTPUT, False
            for c, q in enumerate(self.col_pins):
                if not q.value:
                    pressed.append(self.keys[r][c])
            p.direction, p.pull = Direction.INPUT, Pull.UP
        return pressed
)py", nullptr},
    {"RpiMotorLib.RpiMotorLib", Book::Pi, R"py(
import RPi.GPIO as GPIO
import time
GPIO.setmode(GPIO.BCM)
GPIO.setwarnings(False)
class StopMotorInterrupt(Exception):
    pass
class BYJMotor:
    def __init__(self, name="BYJMotorX", motor_type="28BYJ"):
        self.name, self.motor_type, self.stop_motor = name, motor_type, False
    def motor_stop(self):
        self.stop_motor = True
    # 'steps' are rounds of the whole pattern: 512 of them turn a 28BYJ-48 once.
    def motor_run(self, gpiopins, wait=0.001, steps=512, ccwise=False, verbose=False, steptype="half", initdelay=0.001):
        if steps < 0:
            raise ValueError("Error: Steps must be positive")
        self.stop_motor = False
        for pin in gpiopins:
            GPIO.setup(pin, GPIO.OUT)
            GPIO.output(pin, False)
        time.sleep(initdelay)
        half = [(0,), (0, 1), (1,), (1, 2), (2,), (2, 3), (3,), (3, 0)]
        kinds = {"half": half, "full": half[1::2], "wave": half[0::2]}
        if steptype not in kinds:
            raise ValueError("Error: unknown step type : half, full or wave")
        order = kinds[steptype]
        if ccwise:
            order = order[::-1]
        try:
            for k in range(steps):
                for on in order:
                    if self.stop_motor:
                        raise StopMotorInterrupt
                    for n, pin in enumerate(gpiopins):
                        GPIO.output(pin, n in on)
                    time.sleep(wait)
        except StopMotorInterrupt:
            print("Stop Motor Interrupt : RpiMotorLib: ")
        finally:
            for pin in gpiopins:
                GPIO.output(pin, False)
        if verbose:
            print("RpiMotorLib, Motor Run finished, Details:.")
            print("Motor type = {}".format(self.motor_type))
            print("Initial delay = {}".format(initdelay))
            print("GPIO pins = {}".format(gpiopins))
            print("Wait time = {}".format(wait))
            print("Number of step sequences = {}".format(steps))
            print("Counter clockwise = {}".format(ccwise))
class A4988Nema:
    MODES = {"A4988": {"Full": (0, 0, 0), "Half": (1, 0, 0), "1/4": (0, 1, 0), "1/8": (1, 1, 0), "1/16": (1, 1, 1)},
             "DRV8825": {"Full": (0, 0, 0), "Half": (1, 0, 0), "1/4": (0, 1, 0), "1/8": (1, 1, 0), "1/16": (0, 0, 1), "1/32": (1, 0, 1)}}
    def __init__(self, direction_pin, step_pin, mode_pins, motor_type="A4988"):
        self.direction_pin, self.step_pin, self.mode_pins = direction_pin, step_pin, mode_pins or ()
        self.motor_type, self.stop_motor = motor_type, False
    def motor_stop(self):
        self.stop_motor = True
    def motor_go(self, clockwise=False, steptype="Full", steps=200, stepdelay=0.005, verbose=False, initdelay=0.05):
        self.stop_motor = False
        modes = self.MODES.get(self.motor_type)
        if modes is None or steptype not in modes:
            raise ValueError("Error: invalid motor or step type: {} {}".format(self.motor_type, steptype))
        for pin in (self.direction_pin, self.step_pin) + tuple(self.mode_pins):
            GPIO.setup(pin, GPIO.OUT)
        GPIO.output(self.direction_pin, clockwise)
        for pin, level in zip(self.mode_pins, modes[steptype]):
            GPIO.output(pin, level)
        try:
            time.sleep(initdelay)
            for k in range(steps):
                if self.stop_motor:
                    raise StopMotorInterrupt
                GPIO.output(self.step_pin, True)
                time.sleep(stepdelay)
                GPIO.output(self.step_pin, False)
                time.sleep(stepdelay)
        except StopMotorInterrupt:
            print("Stop Motor Interrupt : RpiMotorLib: ")
        finally:
            for pin in (self.direction_pin, self.step_pin) + tuple(self.mode_pins):
                GPIO.output(pin, False)
        if verbose:
            print("RpiMotorLib, Motor Run finished, Details:.")
            print("Motor type = {}".format(self.motor_type))
            print("Clockwise = {}".format(clockwise))
            print("Step Type = {}".format(steptype))
            print("Number of steps = {}".format(steps))
            print("Step Delay = {}".format(stepdelay))
            print("Intial delay = {}".format(initdelay))
)py", nullptr},
    // ---- MicroPython
    {"rotary", Book::Micro, R"py(
MOVES = (0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0)  # by CLK and DT before (8, 4) and now (2, 1)
class Rotary:
    RANGE_UNBOUNDED, RANGE_WRAP, RANGE_BOUNDED = 1, 2, 3
    def __init__(self, min_val, max_val, incr, reverse, range_mode, half_step, invert):
        self._min, self._max, self._incr, self._sign = min_val, max_val, incr, -1 if reverse else 1
        self._mode, self._half, self._rest = range_mode, half_step, 0 if invert else 3
        self._value, self._listener, self._quarters, self._was = min_val, [], 0, None
    def set(self, value=None, min_val=None, incr=None, max_val=None, reverse=None, range_mode=None):
        self._hal_disable_irq()
        if value is not None:
            self._value = value
        if min_val is not None:
            self._min = min_val
        if max_val is not None:
            self._max = max_val
        if incr is not None:
            self._incr = incr
        if reverse is not None:
            self._sign = -1 if reverse else 1
        if range_mode is not None:
            self._mode = range_mode
        self._quarters, self._was = 0, None
        self._hal_enable_irq()
    def value(self):
        return self._value
    def reset(self):
        self._value = 0
    def close(self):
        self._hal_close()
    def add_listener(self, fn):
        self._listener.append(fn)
    def remove_listener(self, fn):
        if fn not in self._listener:
            raise ValueError("{} is not an installed listener".format(fn))
        self._listener.remove(fn)
    def _process_rotary_pins(self, pin):
        now = self._hal_get_clk_value() << 1 | self._hal_get_dt_value()
        was = self._rest if self._was is None else self._was
        self._was = now
        self._quarters += MOVES[was << 2 | now]
        if now != self._rest and not (self._half and now == 3 - self._rest):
            return
        n = (self._quarters > 1) - (self._quarters < -1)
        self._quarters = 0
        if not n:
            return
        before, v = self._value, self._value + n * self._sign * self._incr
        if self._mode == self.RANGE_WRAP:
            v = self._min + (v - self._min) % (self._max - self._min + 1)
        elif self._mode == self.RANGE_BOUNDED:
            v = max(self._min, min(self._max, v))
        self._value = v
        if v != before:
            for fn in list(self._listener):
                fn()
)py", nullptr},
    {"rotary_irq_esp", Book::Micro, R"py(
from machine import Pin
from rotary import Rotary
class RotaryIRQ(Rotary):
    def __init__(self, pin_num_clk, pin_num_dt, min_val=0, max_val=10, incr=1, reverse=False, range_mode=Rotary.RANGE_UNBOUNDED, pull_up=False, half_step=False, invert=False):
        super().__init__(min_val, max_val, incr, reverse, range_mode, half_step, invert)
        pull = Pin.PULL_UP if pull_up else None
        self._pin_clk, self._pin_dt = Pin(pin_num_clk, Pin.IN, pull), Pin(pin_num_dt, Pin.IN, pull)
        self._hal_enable_irq()
    def _hal_enable_irq(self):
        self._pin_clk.irq(self._process_rotary_pins, Pin.IRQ_RISING | Pin.IRQ_FALLING)
        self._pin_dt.irq(self._process_rotary_pins, Pin.IRQ_RISING | Pin.IRQ_FALLING)
    def _hal_disable_irq(self):
        self._pin_clk.irq(None)
        self._pin_dt.irq(None)
    def _hal_close(self): self._hal_disable_irq()
    def _hal_get_clk_value(self): return self._pin_clk.value()
    def _hal_get_dt_value(self): return self._pin_dt.value()
)py", nullptr},
    {"rotary_irq_rp2", Book::Micro, "from rotary_irq_esp import RotaryIRQ\n", nullptr},
};

}  // namespace

const std::vector<Book>& controlBooks() { return kBooks; }

}  // namespace ckt
