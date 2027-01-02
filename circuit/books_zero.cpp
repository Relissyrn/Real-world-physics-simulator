// =============================================================================
//  circuit/books_zero.cpp  -  the rest of gpiozero
// =============================================================================
//  LED, Button, Motor and their like are the machine's own (gadgets.cpp). What
//  gpiozero puts together out of them is written here: boards of lamps and of
//  buttons, robots, the computer's own temperature, and devices that take their
//  values from others (source, values).
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

const std::vector<Book> kBooks = {
    // (gpiozero hands out these names as its own: moduleAttribute())
    {"_zero", Book::Pi, R"py(
from gpiozero import LED, PWMLED, Button, Motor, Buzzer, OutputDevice, PWMOutputDevice
from collections import namedtuple
from threading import Thread
from time import sleep, time, gmtime, localtime
import _core

__version__ = "2.0.1"
class GPIOZeroError(Exception):
    pass
class CompositeDeviceError(GPIOZeroError):
    pass
class DeviceClosed(GPIOZeroError):
    pass
class BadPinFactory(GPIOZeroError):
    pass

def _values(d):  # what 'values' of the machine's own devices gives
    while True:
        yield d.value
def _feed(d, s):
    for v in (s.values if hasattr(s, "values") else s):
        if d.source is not s:
            return
        d.value = v
        sleep(d.source_delay)
def _colour(d, part):  # an RGBLED's color, red, green and blue are what colorzero makes of its value
    import colorzero
    c = colorzero.Color(*d.value)
    return c if part == "color" else getattr(c, part)
def _call(f, d):
    if f is not None:
        f(d) if _core.takes(f) else f()

class Device:
    pin_factory = None
    closed = False
    source_delay = 0.01
    _source = None
    def close(self):
        self.closed = True
    def __enter__(self):
        return self
    def __exit__(self, *a):
        self.close()
    @property
    def values(self):
        while True:
            yield self.value
    @property
    def source(self):
        return self._source
    @source.setter
    def source(self, s):
        self._source = s
        if s is not None:
            Thread(target=_feed, args=(self, s), daemon=True).start()
    @property
    def is_active(self):
        return bool(self.value)
    def __repr__(self):
        return "<gpiozero." + type(self).__name__ + " object>"
GPIODevice = Device

class CompositeDevice(Device):
    def __init__(self, *devices, _order=None, pin_factory=None, **named):
        self._own(devices, named, _order)
    def _own(self, devices, named, order=None):
        order = list(order or sorted(named))
        self._named = named
        self._all = tuple(devices) + tuple([named[k] for k in order])
        self._tuple = namedtuple(type(self).__name__ + "Value", ["device_%d" % i for i in range(len(devices))] + order)
    def __getattr__(self, name):
        if name != "_named" and name in self._named:
            return self._named[name]
        raise AttributeError("no such attribute " + name)
    @property
    def all(self):
        return self._all
    @property
    def value(self):
        return self._tuple(*[d.value for d in self._all])
    @property
    def is_active(self):
        return any([d.is_active for d in self._all])
    def __len__(self):
        return len(self._all)
    def __getitem__(self, i):
        return self._all[i]
    def __iter__(self):
        return iter(self._all)
    def close(self):
        self._source = None
        for d in self._all:
            d.close()
        self.closed = True

class CompositeOutputDevice(CompositeDevice):
    def on(self):
        for d in self._all:
            d.on()
    def off(self):
        for d in self._all:
            d.off()
    def toggle(self):
        for d in self._all:
            d.toggle()
    @property
    def value(self):
        return self._tuple(*[d.value for d in self._all])
    @value.setter
    def value(self, v):
        for d, x in zip(self._all, v):
            d.value = x

class LEDCollection(CompositeOutputDevice):
    def __init__(self, *pins, pwm=False, active_high=True, initial_value=False, pin_factory=None, _order=None, **named):
        self._pwm = pwm
        def one(p):
            if isinstance(p, (list, tuple)):
                return LEDBoard(*p, pwm=pwm, active_high=active_high, initial_value=initial_value)
            if isinstance(p, dict):
                return LEDBoard(pwm=pwm, active_high=active_high, initial_value=initial_value, **p)
            if not isinstance(p, (int, str)):
                return p
            return (PWMLED if pwm else LED)(p, active_high=active_high, initial_value=initial_value)
        self._own([one(p) for p in pins], {k: one(p) for k, p in named.items()}, _order)
        self.leds = tuple([l for d in self._all for l in (d.leds if hasattr(d, "leds") else (d,))])
    @property
    def active_high(self):
        return self[0].active_high

class LEDBoard(LEDCollection):
    def on(self, *which):
        for d in ([self._all[i] for i in which] if which else self._all):
            d.on()
    def off(self, *which):
        for d in ([self._all[i] for i in which] if which else self._all):
            d.off()
    def toggle(self, *which):
        for d in ([self._all[i] for i in which] if which else self._all):
            d.toggle()
    def blink(self, on_time=1, off_time=1, fade_in_time=0, fade_out_time=0, n=None, background=True):
        if not self._pwm and (fade_in_time or fade_out_time):
            raise ValueError("fade_in_time must be 0 with non-PWM LEDs")
        for d in self.leds:
            wait = background or d is not self.leds[-1]
            if self._pwm:
                d.blink(on_time, off_time, fade_in_time, fade_out_time, n, wait)
            else:
                d.blink(on_time, off_time, n, wait)
    def pulse(self, fade_in_time=1, fade_out_time=1, n=None, background=True):
        self.blink(0, 0, fade_in_time, fade_out_time, n, background)

class LEDBarGraph(LEDCollection):
    def __init__(self, *pins, pwm=False, active_high=True, initial_value=0.0, pin_factory=None):
        super().__init__(*pins, pwm=pwm, active_high=active_high)
        self.value = initial_value
    @property
    def value(self):
        v = sum([d.value for d in self._all]) / len(self._all)
        return -v if self._all[-1].value > self._all[0].value else v
    @value.setter
    def value(self, v):
        if not -1 <= v <= 1:
            raise OutputDeviceBadValue("LEDBarGraph value must be between -1 and 1")
        n = len(self._all)
        lit = self._all
        if v < 0:
            lit, v = lit[::-1], -v
        for i, d in enumerate(lit):
            d.value = min(1, max(0, n * v - i)) if self._pwm else v >= (i + 1) / n - 1e-12
    @property
    def lit_count(self):
        return round(abs(self.value) * len(self._all)) * (-1 if self.value < 0 else 1)
    @lit_count.setter
    def lit_count(self, n):
        self.value = n / len(self._all)

class ButtonBoard(CompositeDevice):
    when_pressed = when_released = when_held = when_changed = None
    def __init__(self, *pins, pull_up=True, active_state=None, bounce_time=None, hold_time=1, hold_repeat=False, pin_factory=None, _order=None, **named):
        def one(p):
            return Button(p, pull_up=pull_up, active_state=active_state, bounce_time=bounce_time, hold_time=hold_time, hold_repeat=hold_repeat)
        self._own([one(p) for p in pins], {k: one(p) for k, p in named.items()}, _order)
        self._was = 0
        for b in self._all:
            b.when_pressed = b.when_released = self._look
            b.when_held = self._holds
    def _look(self):
        n = sum([b.value for b in self._all])
        was, self._was = self._was, n
        _call(self.when_changed, self)
        if n and not was:
            _call(self.when_pressed, self)
        if was and not n:
            _call(self.when_released, self)
    def _holds(self):
        _call(self.when_held, self)
    @property
    def is_pressed(self):
        return any([b.is_pressed for b in self._all])
    def wait_for_press(self, timeout=None):
        end = None if timeout is None else time() + timeout
        while not self.is_pressed:
            if end is not None and time() >= end:
                return False
            sleep(0.001)
        return True
    def wait_for_release(self, timeout=None):
        end = None if timeout is None else time() + timeout
        while self.is_pressed:
            if end is not None and time() >= end:
                return False
            sleep(0.001)
        return True


class RotaryEncoder(CompositeDevice):
    when_rotated = when_rotated_clockwise = when_rotated_counter_clockwise = when_activated = when_deactivated = None
    _MOVES = (0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0)  # by which of a and b are low before (8, 4) and now (2, 1)
    def __init__(self, a, b, *, bounce_time=None, max_steps=16, threshold_steps=(0, 0), wrap=False, pin_factory=None):
        if threshold_steps[1] < threshold_steps[0]:
            raise ValueError("maximum threshold must not be less than the minimum")
        self._max, self._threshold, self._wrap = max_steps, threshold_steps, bool(wrap)
        self._steps = self._quarters = self._was = self._right = self._left = 0
        self._own((), {k: Button(p, bounce_time=bounce_time) for k, p in (("a", a), ("b", b))}, ("a", "b"))
        for p in self._all:
            p.when_pressed = p.when_released = self._look
    def _look(self):
        now = 2 * self._all[0].is_pressed + self._all[1].is_pressed
        self._quarters += self._MOVES[self._was << 2 | now]
        self._was = now
        if now == 0:  # both are open again: a click is over
            n = (self._quarters > 2) - (self._quarters < -2)
            self._quarters = 0
            if n:
                self._turned(n)
    def _turned(self, n):
        was, steps = self.is_active, self._steps + n
        if self._max and abs(steps) > self._max:
            steps = -n * self._max if self._wrap else n * self._max
        self._steps = steps
        if n > 0:
            self._right += 1
            _call(self.when_rotated_clockwise, self)
        else:
            self._left += 1
            _call(self.when_rotated_counter_clockwise, self)
        _call(self.when_rotated, self)
        if self.is_active != was:
            _call(self.when_deactivated if was else self.when_activated, self)
    @property
    def steps(self):
        return self._steps
    @steps.setter
    def steps(self, n):
        self._steps = int(max(-self._max, min(self._max, n)) if self._max else n)
    @property
    def value(self):
        return self._steps / self._max if self._max else 0
    @value.setter
    def value(self, v):
        self._steps = int(max(-1, min(1, float(v))) * self._max)
    max_steps = property(lambda self: self._max)
    threshold_steps = property(lambda self: self._threshold)
    wrap = property(lambda self: self._wrap)
    @property
    def is_active(self):
        return self._threshold[0] <= self._steps <= self._threshold[1]
    def _waits(self, count, timeout):
        n, end = count(), None if timeout is None else time() + timeout
        while count() == n:
            if end is not None and time() >= end:
                return False
            sleep(0.001)
        return True
    def wait_for_rotate(self, timeout=None):
        return self._waits(lambda: self._right + self._left, timeout)
    def wait_for_rotate_clockwise(self, timeout=None):
        return self._waits(lambda: self._right, timeout)
    def wait_for_rotate_counter_clockwise(self, timeout=None):
        return self._waits(lambda: self._left, timeout)

)py" R"py(
class TrafficLights(LEDBoard):
    def __init__(self, red=None, amber=None, green=None, pwm=False, initial_value=False, yellow=None, pin_factory=None):
        if amber is not None and yellow is not None:
            raise OutputDeviceBadValue('Only one of amber or yellow can be specified')
        names = {"red": red, "yellow" if amber is None else "amber": yellow if amber is None else amber, "green": green}
        names = {k: p for k, p in names.items() if p is not None}
        super().__init__(pwm=pwm, initial_value=initial_value, _order=[k for k in ("red", "amber", "yellow", "green") if k in names], **names)
    def __getattr__(self, name):
        if name == "amber" and "yellow" in self._named or name == "yellow" and "amber" in self._named:
            name = "yellow" if name == "amber" else "amber"
        return super().__getattr__(name)
class PiTraffic(TrafficLights):
    def __init__(self, pwm=False, initial_value=False, pin_factory=None):
        super().__init__(9, 10, 11, pwm=pwm, initial_value=initial_value)
class PiStop(TrafficLights):
    def __init__(self, location=None, pwm=False, initial_value=False, pin_factory=None):
        at = {"A": (7, 8, 25), "A+": (21, 20, 16), "B": (10, 9, 11), "B+": (13, 19, 26), "C": (18, 15, 14), "D": (2, 3, 4)}
        if location not in at:
            raise ValueError("location must be one of: A, A+, B, B+, C, D")
        super().__init__(*at[location], pwm=pwm, initial_value=initial_value)
class TrafficHat(CompositeOutputDevice):
    def __init__(self, pwm=False, pin_factory=None):
        self._own((), {"lights": TrafficLights(24, 23, 22, pwm=pwm), "buzzer": Buzzer(5), "button": Button(25)}, ("lights", "buzzer", "button"))
    def on(self):
        self.lights.on(), self.buzzer.on()
    def off(self):
        self.lights.off(), self.buzzer.off()

class PhaseEnableMotor(CompositeDevice):
    def __init__(self, phase, enable, pwm=True, pin_factory=None):
        self._own((), {"phase_device": OutputDevice(phase), "enable_device": PWMOutputDevice(enable) if pwm else OutputDevice(enable)}, ("phase_device", "enable_device"))
    @property
    def value(self):
        v = self.enable_device.value
        return -v if self.phase_device.value else v
    @value.setter
    def value(self, v):
        if not -1 <= v <= 1:
            raise OutputDeviceBadValue("Motor value must be between -1 and 1")
        self.forward(v) if v > 0 else self.backward(-v) if v < 0 else self.stop()
    @property
    def is_active(self):
        return self.value != 0
    def forward(self, speed=1):
        self.enable_device.off()
        self.phase_device.off()
        self.enable_device.value = speed
    def backward(self, speed=1):
        self.enable_device.off()
        self.phase_device.on()
        self.enable_device.value = speed
    def reverse(self):
        self.value = -self.value
    def stop(self):
        self.enable_device.off()

class Robot(CompositeDevice):
    def __init__(self, left=None, right=None, pwm=True, pin_factory=None, left_motor=None, right_motor=None):
        def one(m):
            return Motor(*m, pwm=pwm) if isinstance(m, (list, tuple)) else m
        self._own((), {"left_motor": one(left if left is not None else left_motor), "right_motor": one(right if right is not None else right_motor)}, ("left_motor", "right_motor"))
    @property
    def value(self):
        return self._tuple(self.left_motor.value, self.right_motor.value)
    @value.setter
    def value(self, v):
        self.left_motor.value, self.right_motor.value = v
    def forward(self, speed=1, curve_left=0, curve_right=0):
        self.left_motor.forward(speed * (1 - curve_left))
        self.right_motor.forward(speed * (1 - curve_right))
    def backward(self, speed=1, curve_left=0, curve_right=0):
        self.left_motor.backward(speed * (1 - curve_left))
        self.right_motor.backward(speed * (1 - curve_right))
    def left(self, speed=1):
        self.left_motor.backward(speed)
        self.right_motor.forward(speed)
    def right(self, speed=1):
        self.left_motor.forward(speed)
        self.right_motor.backward(speed)
    def reverse(self):
        self.left_motor.value, self.right_motor.value = -self.left_motor.value, -self.right_motor.value
    def stop(self):
        self.left_motor.stop()
        self.right_motor.stop()
class PhaseEnableRobot(Robot):
    def __init__(self, left=None, right=None, pwm=True, pin_factory=None):
        super().__init__(PhaseEnableMotor(*left, pwm=pwm), PhaseEnableMotor(*right, pwm=pwm))

def LEDCharFont(font):
    return font
_SHAPES = {" ": 0, "0": 0x3F, "1": 0x06, "2": 0x5B, "3": 0x4F, "4": 0x66, "5": 0x6D, "6": 0x7D, "7": 0x07, "8": 0x7F, "9": 0x6F, "A": 0x77, "B": 0x7C, "C": 0x39, "D": 0x5E, "E": 0x79, "F": 0x71,
           "G": 0x3D, "H": 0x76, "I": 0x30, "J": 0x1E, "L": 0x38, "N": 0x54, "O": 0x5C, "P": 0x73, "Q": 0x67, "R": 0x50, "S": 0x6D, "T": 0x78, "U": 0x3E, "Y": 0x6E, "-": 0x40, "_": 0x08, "=": 0x48}
class LEDCharDisplay(LEDCollection):
    def __init__(self, *pins, dp=None, font=None, pwm=False, active_high=True, initial_value=" ", pin_factory=None):
        super().__init__(*(pins + (() if dp is None else (dp,))), pwm=pwm, active_high=active_high)
        self._dots, self._shown = dp is not None, " "
        self.font = font or {c: tuple([bits >> k & 1 for k in range(7)]) for c, bits in _SHAPES.items()}
        self.value = initial_value
    @property
    def value(self):
        return self._shown
    @value.setter
    def value(self, v):
        c = v[:1] or " "
        shape = self.font.get(c, self.font.get(c.upper()))
        if shape is None:
            raise ValueError("there is no shape for the character %r" % c)
        for d, x in zip(self._all, tuple(shape) + ((v[1:2] == ".",) if self._dots else ())):
            d.value = x
        self._shown = v

class _Inside(Device):  # what the computer knows of itself
    event_delay = 1.0
    _on = _off = None
    _runs = False
    def _watch(self):
        was = self.is_active
        while self._on is not None or self._off is not None:
            sleep(self.event_delay)
            now = self.is_active
            if now != was:
                was = now
                _call(self._on if now else self._off, self)
        self._runs = False
    def _begin(self):
        if not self._runs:
            self._runs = True
            Thread(target=self._watch, daemon=True).start()
    @property
    def when_activated(self):
        return self._on
    @when_activated.setter
    def when_activated(self, f):
        self._on = f
        self._begin()
    @property
    def when_deactivated(self):
        return self._off
    @when_deactivated.setter
    def when_deactivated(self, f):
        self._off = f
        self._begin()
class CPUTemperature(_Inside):
    def __init__(self, sensor_file="/sys/class/thermal/thermal_zone0/temp", min_temp=0.0, max_temp=100.0, threshold=80.0, event_delay=5.0, pin_factory=None):
        self.sensor_file, self.min_temp, self.max_temp, self.threshold, self.event_delay = sensor_file, min_temp, max_temp, threshold, event_delay
    @property
    def temperature(self):
        with open(self.sensor_file) as f:
            return float(f.read().strip()) / 1000
    @property
    def value(self):
        return (self.temperature - self.min_temp) / (self.max_temp - self.min_temp)
    @property
    def is_active(self):
        return self.temperature > self.threshold
class LoadAverage(_Inside):
    load_average = 0.25
    def __init__(self, load_average_file="/proc/loadavg", min_load_average=0.0, max_load_average=1.0, threshold=0.8, minutes=5, event_delay=5.0, pin_factory=None):
        self._low, self._high, self.threshold, self.event_delay = min_load_average, max_load_average, threshold, event_delay
    @property
    def value(self):
        return (self.load_average - self._low) / (self._high - self._low)
    @property
    def is_active(self):
        return self.load_average > self.threshold
class DiskUsage(_Inside):
    usage = 18.6
    def __init__(self, filesystem="/", threshold=90.0, event_delay=30.0, pin_factory=None):
        self.filesystem, self.threshold, self.event_delay = filesystem, threshold, event_delay
    @property
    def value(self):
        return self.usage / 100
    @property
    def is_active(self):
        return self.usage > self.threshold
class TimeOfDay(_Inside):
    def __init__(self, start_time, end_time, utc=True, event_delay=5.0, pin_factory=None):
        self.start_time, self.end_time, self.utc, self.event_delay = start_time, end_time, utc, event_delay
    @property
    def value(self):
        def seconds(t):
            return t.hour * 3600 + t.minute * 60 + t.second
        t = gmtime()
        now, a, z = t[3] * 3600 + t[4] * 60 + t[5], seconds(self.start_time), seconds(self.end_time)
        return int(a <= now <= z if a < z else not z < now < a)
# Which board this is, as gpiozero tells it (the pins of its header are left out).
PiBoardInfo = namedtuple("PiBoardInfo", "revision model pcb_revision released soc manufacturer memory storage usb usb3 ethernet eth_speed wifi bluetooth csi dsi")
def pi_info(revision=None):
    rows = {"PI5": ("c04170", "5B", "1.0", "2023Q4", "BCM2712", "Sony", 4096, "MicroSD", 4, 2, 1, 1000, True, True, 2, 2),
            "PIZERO": ("902120", "Zero2W", "1.0", "2021Q4", "BCM2837", "Sony", 512, "MicroSD", 1, 0, 0, 0, True, True, 1, 0)}
    return PiBoardInfo(*rows.get(_core.board(), ("c03114", "4B", "1.4", "2020Q2", "BCM2711", "Sony", 4096, "MicroSD", 4, 2, 1, 1000, True, True, 1, 1)))
)py", nullptr},
    {"gpiozero.tools", Book::Pi, R"py(
from collections import deque
from math import sin, cos, pi
from time import sleep
import random as _random
def _of(v):
    return v.values if hasattr(v, "values") else v
def negated(values):
    for v in _of(values):
        yield not v
def inverted(values, input_min=0, input_max=1):
    if input_min >= input_max:
        raise ValueError("input_min must be smaller than input_max")
    for v in _of(values):
        yield input_min + input_max - v
def scaled(values, output_min, output_max, input_min=0, input_max=1):
    if input_min >= input_max:
        raise ValueError("input_min must be smaller than input_max")
    for v in _of(values):
        yield (v - input_min) / (input_max - input_min) * (output_max - output_min) + output_min
def clamped(values, output_min=0, output_max=1):
    if output_min >= output_max:
        raise ValueError("output_min must be smaller than output_max")
    for v in _of(values):
        yield min(max(v, output_min), output_max)
def absoluted(values):
    for v in _of(values):
        yield abs(v)
def quantized(values, steps, input_min=0, input_max=1):
    if steps < 1:
        raise ValueError("steps must be 1 or larger")
    for v in scaled(values, 0, 1, input_min=input_min, input_max=input_max):
        yield int(v * steps) / steps * (input_max - input_min) + input_min
def booleanized(values, min_value, max_value, hysteresis=0):
    if min_value >= max_value:
        raise ValueError("min_value must be smaller than max_value")
    last = None
    for v in _of(values):
        if v < min_value:
            new = "below"
        elif v > max_value:
            new = "above"
        else:
            new = "in"
        if last is None or new == last or not hysteresis:
            last = new
        elif last == "in":
            if v < min_value - hysteresis or v > max_value + hysteresis:
                last = new
        elif new != "in" or min_value + hysteresis <= v <= max_value - hysteresis:
            last = new
        yield last == "in"
def _pairs(all):
    all = [iter(_of(v)) for v in all]
    while True:
        yield [next(v) for v in all]
def all_values(*values):
    for v in _pairs(values):
        yield all(v)
def any_values(*values):
    for v in _pairs(values):
        yield any(v)
def averaged(*values):
    for v in _pairs(values):
        yield sum(v) / len(v)
def summed(*values):
    for v in _pairs(values):
        yield sum(v)
def multiplied(*values):
    for v in _pairs(values):
        p = 1
        for x in v:
            p *= x
        yield p
def zip_values(*devices):
    for v in _pairs(devices):
        yield tuple(v)
def queued(values, qsize):
    if qsize < 1:
        raise ValueError("qsize must be 1 or larger")
    q = []
    for v in _of(values):
        q.append(v)
        if len(q) >= qsize:
            yield q.pop(0)
def smoothed(values, qsize, average=None):
    if qsize < 1:
        raise ValueError("qsize must be 1 or larger")
    q = []
    for v in _of(values):
        q.append(v)
        if len(q) > qsize:
            q.pop(0)
        if len(q) == qsize:
            yield sum(q) / qsize if average is None else average(q)
def pre_delayed(values, delay):
    for v in _of(values):
        sleep(delay)
        yield v
def post_delayed(values, delay):
    for v in _of(values):
        yield v
        sleep(delay)
def pre_periodic_filtered(values, block, repeat_after):
    n = 0
    for v in _of(values):
        if (n < block) if repeat_after == 0 else (n % (block + repeat_after) < block):
            n += 1
            continue
        n += 1
        yield v
def post_periodic_filtered(values, repeat_after, block):
    n = 0
    for v in _of(values):
        if n % (repeat_after + block) < repeat_after:
            yield v
        n += 1
def random_values():
    while True:
        yield _random.random()
def _wave(f, period):
    n = 0
    while True:
        yield f(2 * pi * n / period)
        n = (n + 1) % period
def sin_values(period=360):
    return _wave(sin, period)
def cos_values(period=360):
    return _wave(cos, period)
def alternating_values(initial_value=False):
    v = initial_value
    while True:
        yield v
        v = not v
def ramping_values(period=360):
    step, v = 2 / period, 0
    while True:
        yield v
        v += step
        if v > 1 or v < 0:
            step = -step
            v += step
)py", nullptr},
    {"gpiozero.pins", Book::Pi, "class Factory:\n    def __init__(self, host=None, port=None, chip=None):\n        pass\n    def close(self):\n        pass\n", nullptr},
    {"gpiozero.pins.pigpio", Book::Pi, "from gpiozero.pins import Factory as PiGPIOFactory\n", nullptr},
    {"gpiozero.pins.lgpio", Book::Pi, "from gpiozero.pins import Factory as LGPIOFactory\n", nullptr},
    {"gpiozero.pins.rpigpio", Book::Pi, "from gpiozero.pins import Factory as RPiGPIOFactory\n", nullptr},
    {"gpiozero.pins.native", Book::Pi, "from gpiozero.pins import Factory as NativeFactory\n", nullptr},
    {"gpiozero.pins.mock", Book::Pi, "from gpiozero.pins import Factory as MockFactory\n", nullptr}};

}  // namespace

const std::vector<Book>& zeroBooks() { return kBooks; }

}  // namespace ckt
