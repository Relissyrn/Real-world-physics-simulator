// =============================================================================
//  circuit/books_letters.cpp  -  text displays, above all those with sixteen pins: the libraries
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

const std::vector<Book> kBooks = {
    // ---- The chip with its wires at pins of the computer, for every language but the sketches' (which has its library's own pace)
    {"_lcd16", Book::Pi | Book::Micro, R"py(
import _wires, time
from _lcd import Chip
class Bare(Chip):
    def __init__(self, rs, e, data, cols, rows, rw=255):
        self.rs, self.rw, self.e, self.data, self.cols, self.rows = rs, rw, e, tuple(data), cols, rows
        self.shown, self.way = 4, 2
        _wires.panel((rs, rw, e) + self.data)
        for p in (rs, rw, e) + self.data:
            if p != 255:
                _wires.output(p, 0)
    def put(self, v):  # the moment E goes down, the display takes what lies at its data pins
        for p in self.data:
            _wires.output(p, v & 1)
            v >>= 1
        e = self.e
        _wires.output(e, 0)
        time.sleep(0.000001)
        _wires.output(e, 1)
        time.sleep(0.000001)
        _wires.output(e, 0)
        time.sleep(0.0001)
    def tell(self, v, letter):
        _wires.output(self.rs, letter)
        if self.rw != 255:
            _wires.output(self.rw, 0)
        if len(self.data) > 4:
            self.put(v)
        else:
            self.put(v >> 4)
            self.put(v)
    def command(self, v): self.tell(v, 0)
    def write(self, v): self.tell(v, 1)
)py", nullptr},

    // ---- Raspberry Pi
    {"RPLCD.lcd", Book::Pi, R"py(
from _lcd import CODES
LATIN = "¡¢£¤¥¦§©ª«®±²³¶·¹º»¼½¾¿"  # these have their usual codes in the European letters, A02
def codes(charmap):
    if charmap == "A00":
        return lambda c: 0x20 if c in "\\~" else ord(c) if c < "\x80" else CODES.get(c, 0x20)
    if charmap in ("A02", "ST0B"):
        return lambda c: ord(c) if c < "\x80" or "À" <= c <= "ÿ" or c in LATIN else 0xb5 if c in "µμ" else 0x20
    raise ValueError('The "charmap" argument must be either "A00", "A02" or "ST0B"')
class Config:
    def __init__(self, rows, cols, dotsize): self.rows, self.cols, self.dotsize = rows, cols, dotsize
class BaseCharLCD:
    def _start(self, chip, cols, rows, dotsize, charmap, auto_linebreaks):
        assert dotsize in (8, 10), "The ``dotsize`` argument should be either 8 or 10."
        self._code = codes(charmap)
        self.lcd, self.auto_linebreaks, self.recent_auto_linebreak = Config(rows, cols, dotsize), auto_linebreaks, False
        self._at, self._align, self._shift, self._mode = (0, 0), "left", "cursor", "hide"
        self._c = chip
        chip.begin()
        self._forget()
    def _forget(self):  # it writes only what has changed
        self._at = (0, 0)
        self._has = [[0x20] * self.lcd.cols for r in range(self.lcd.rows)]
    def clear(self):
        self._c.clear()
        self._forget()
    def home(self):
        self._c.home()
        self._at = (0, 0)
    def command(self, value): self._c.command(value)
    def shift_display(self, amount):
        for i in range(abs(amount)):
            self._c.command(0x18 if amount < 0 else 0x1c)
    def create_char(self, location, bitmap):
        assert 0 <= location <= 7, "Only locations 0-7 are valid."
        assert len(bitmap) == 8, "Bitmap should have exactly 8 rows."
        self._c.letter(location, bitmap)
        self.cursor_pos = self._at
    @property
    def cursor_pos(self): return self._at
    @cursor_pos.setter
    def cursor_pos(self, value):
        if not isinstance(value, (tuple, list)) or len(value) != 2:
            raise ValueError("Cursor position should be determined by a 2-tuple.")
        if self.auto_linebreaks and not (0 <= value[0] < self.lcd.rows and 0 <= value[1] < self.lcd.cols):
            raise ValueError("Cursor position {pos!r} invalid on a {lcd.rows}x{lcd.cols} LCD.".format(pos=value, lcd=self.lcd))
        self._at = tuple(value)
        self._c.move(value[1], value[0])
    def write(self, value):
        row, col = self._at
        there = 0 <= col < self.lcd.cols
        new = not there or self._has[row][col] != value
        if new:
            self._c.write(value)
            if there:
                self._has[row][col] = value
        left = self._align == "left"
        col += 1 if left else -1
        self.recent_auto_linebreak = self.auto_linebreaks and not 0 <= col < self.lcd.cols
        if self.recent_auto_linebreak:
            self.cursor_pos = ((row + 1) % self.lcd.rows, 0 if left else self.lcd.cols - 1)
        elif new:
            self._at = (row, col)  # (the display has moved its cursor by itself)
        else:
            self.cursor_pos = (row, col)
    def write_string(self, value):
        skip = False
        for k, c in enumerate(value):
            if skip:
                skip = False
            elif c not in "\r\n":
                self.write(self._code(c))
            elif self.recent_auto_linebreak and value[k:k + 2] in ("\r\n", "\n\r"):
                skip = True
            elif c == "\n":
                self.cursor_pos = ((self._at[0] + 1) % self.lcd.rows, self._at[1])
            else:
                self.cursor_pos = (self._at[0], 0 if self._align == "left" else self.lcd.cols - 1)
    def lf(self): self.write_string("\n")
    def cr(self): self.write_string("\r")
    def crlf(self): self.write_string("\r\n")
    @property
    def display_enabled(self): return self._c.shown & 4 != 0
    @display_enabled.setter
    def display_enabled(self, value): self._c.show(4, value)
    @property
    def cursor_mode(self): return self._mode
    @cursor_mode.setter
    def cursor_mode(self, value):
        if value not in ("hide", "line", "blink"):
            raise ValueError("Cursor mode must be one of `hide`, `line` or `blink`.")
        self._mode = value
        self._c.shown &= 4
        self._c.show({"hide": 0, "line": 2, "blink": 1}[value], True)
    @property
    def text_align_mode(self): return self._align
    @text_align_mode.setter
    def text_align_mode(self, value):
        if value not in ("left", "right"):
            raise ValueError("Text align mode must be either `left` or `right`.")
        self._align = value
        self._c.enter(2, value == "left")
    @property
    def write_shift_mode(self): return self._shift
    @write_shift_mode.setter
    def write_shift_mode(self, value):
        if value not in ("cursor", "display"):
            raise ValueError("Write shift mode must be either `cursor` or `display`.")
        self._shift = value
        self._c.enter(1, value == "display")
)py", nullptr},
    {"RPLCD.i2c", Book::Pi, R"py(
import smbus2
from _lcd import Chip
from RPLCD.lcd import BaseCharLCD
class CharLCD(BaseCharLCD):
    def __init__(self, i2c_expander, address, expander_params=None, port=1, cols=20, rows=4, dotsize=8, charmap="A02", auto_linebreaks=True, backlight_enabled=True):
        if i2c_expander != "PCF8574":
            raise NotImplementedError('I2C expander "%s" is not supported.' % i2c_expander)
        chip = Chip(smbus2.SMBus(port), address, cols, rows)
        chip.light = 8 if backlight_enabled else 0
        self._start(chip, cols, rows, dotsize, charmap, auto_linebreaks)
    def close(self, clear=False):
        if clear:
            self.clear()
    @property
    def backlight_enabled(self): return self._c.light != 0
    @backlight_enabled.setter
    def backlight_enabled(self, value): self._c.lamp(value)
)py", nullptr},
    {"RPLCD.gpio", Book::Pi, R"py(
import time
import RPi.GPIO as GPIO
import _wires
from _lcd16 import Bare
from RPLCD.lcd import BaseCharLCD, codes
class CharLCD(BaseCharLCD):
    def __init__(self, numbering_mode=None, pin_rs=None, pin_rw=None, pin_e=None, pins_data=None, pin_backlight=None, backlight_mode="active_low", backlight_enabled=True,
                 cols=20, rows=4, dotsize=8, charmap="A02", auto_linebreaks=True, compat_mode=False):
        if numbering_mode not in (GPIO.BOARD, GPIO.BCM):
            raise ValueError("Invalid GPIO numbering mode: %s, must be either GPIO.BOARD or GPIO.BCM." % numbering_mode)
        if pin_rs is None:
            raise ValueError("pin_rs is not defined.")
        if pin_e is None:
            raise ValueError("pin_e is not defined.")
        if len(pins_data) not in (4, 8):
            raise ValueError("There should be exactly 4 or 8 data pins.")
        codes(charmap)  # (a wrong one is told before any pin moves)
        self._pins = [pin_rs, pin_e] + list(pins_data) + ([] if pin_rw is None else [pin_rw])
        GPIO.setmode(numbering_mode)
        for p in self._pins:
            GPIO.setup(p, GPIO.OUT)
        self._light, self._low = pin_backlight, backlight_mode == "active_low"
        if pin_backlight is not None:
            GPIO.setup(pin_backlight, GPIO.OUT)
            self.backlight_enabled = backlight_enabled
        gpio = lambda p: 255 if p is None else _wires.number(p, numbering_mode == GPIO.BOARD)
        time.sleep(0.05)
        self._start(Wired(gpio(pin_rs), gpio(pin_e), [gpio(p) for p in pins_data], cols, rows, gpio(pin_rw)), cols, rows, dotsize, charmap, auto_linebreaks)
    def close(self, clear=False):
        if clear:
            self.clear()
        GPIO.cleanup(self._pins)
    @property
    def backlight_enabled(self):
        if self._light is None:
            raise ValueError("You did not configure a GPIO pin for backlight control!")
        return self._lit
    @backlight_enabled.setter
    def backlight_enabled(self, value):
        if self._light is None:
            raise ValueError("You did not configure a GPIO pin for backlight control!")
        if not isinstance(value, bool):
            raise ValueError("backlight_enabled must be set to ``True`` or ``False``.")
        self._lit = value
        GPIO.output(self._light, value != self._low)
class Wired(Bare):
    def begin(self):
        eight = len(self.data) > 4
        for v, pause in ((0x30, 0.0045), (0x30, 0.0001), (0x30, 0)) if eight else ((3, 0.0045), (3, 0.0045), (3, 0.0001), (2, 0)):
            self.command(v)
            time.sleep(pause)
        self.command(0x20 | eight * 0x10 | (self.rows > 1) * 8)
        self.command(8 | self.shown)
        self.clear()
        self.command(4 | self.way)
)py", nullptr},
    {"RPLCD.contextmanagers", Book::Pi, R"py(
class cursor:
    def __init__(self, lcd, row, col): self._lcd, self._at = lcd, (row, col)
    def __enter__(self): self._lcd.cursor_pos = self._at
    def __exit__(self, *e): pass
class cleared:
    def __init__(self, lcd): self._lcd = lcd
    def __enter__(self): self._lcd.clear()
    def __exit__(self, *e): pass
)py", nullptr},
    {"RPLCD", Book::Pi, "from RPLCD.gpio import CharLCD\nfrom RPLCD.contextmanagers import cleared, cursor\n", nullptr},
    {"adafruit_character_lcd.character_lcd", Book::Pi, R"py(
import time
import _wires, digitalio
class Character_LCD:
    LEFT_TO_RIGHT, RIGHT_TO_LEFT = 0, 1
    def __init__(self, reset_dio, enable_dio, d4_dio, d5_dio, d6_dio, d7_dio, columns, lines):
        self.reset, self.enable, self._data, self.columns, self.lines = reset_dio, enable_dio, (d4_dio, d5_dio, d6_dio, d7_dio), columns, lines
        all = (reset_dio, enable_dio) + self._data
        if all_here(all):
            _wires.panel([reset_dio._id, 255, enable_dio._id] + [p._id for p in self._data])
        for p in all:
            p.direction = digitalio.Direction.OUTPUT
        self._message, self._direction, self._align, self.row, self.column = "", 0, False, 0, 0
        self._shown, self._way = 4, 2
        for v in (0x33, 0x32, 0x0c, 0x28, 6):
            self._write8(v)
        self.clear()
    def _write8(self, value, char_mode=False):
        time.sleep(0.001)
        self.reset.value = char_mode
        for half in (value >> 4, value):
            for p in self._data:
                p.value = half & 1
                half >>= 1
            self.enable.value = False
            time.sleep(0.0000001)
            self.enable.value = True
            time.sleep(0.0000001)
            self.enable.value = False
    def home(self):
        self._write8(2)
        time.sleep(0.003)
    def clear(self):
        self._write8(1)
        time.sleep(0.003)
    def _show(self, bit, on):
        self._shown = self._shown | bit if on else self._shown & ~bit
        self._write8(8 | self._shown)
    @property
    def cursor(self): return self._shown & 2 != 0
    @cursor.setter
    def cursor(self, show): self._show(2, show)
    @property
    def blink(self): return self._shown & 1 != 0
    @blink.setter
    def blink(self, blink): self._show(1, blink)
    @property
    def display(self): return self._shown & 4 != 0
    @display.setter
    def display(self, enable): self._show(4, enable)
    def cursor_position(self, column, row):
        self.row, self.column = min(row, self.lines - 1), min(column, self.columns - 1)
        self._write8(0x80 | self.column + (0, 0x40, 0x14, 0x54)[self.row])
    @property
    def message(self): return self._message
    @message.setter
    def message(self, message):
        self._message = message
        line, start, back = self.row, self.column, self._way & 2 == 0
        if message:
            self.cursor_position(self.columns - 1 - start if back else start, line)
        for c in message:
            if c == "\n":
                line += 1
                aligned = self.column if self._align else 0
                self.cursor_position(self.columns - 1 if back and not self._align else aligned, line)
            else:
                self._write8(ord(c), True)
        self.column = self.row = 0
    @property
    def column_align(self): return self._align
    @column_align.setter
    def column_align(self, enable):
        if not isinstance(enable, bool):
            raise ValueError("The column_align value must be either True or False")
        self._align = enable
    @property
    def text_direction(self): return self._direction
    @text_direction.setter
    def text_direction(self, direction):
        self._direction = direction
        if direction in (0, 1):
            self._way = self._way & 1 | (2 if direction == 0 else 0)
            self._write8(4 | self._way)
    def move_left(self): self._write8(0x18)
    def move_right(self): self._write8(0x1c)
    def create_char(self, location, pattern):
        self._write8(0x40 | (location & 7) << 3)
        for k in range(8):
            self._write8(pattern[k], True)
def all_here(pins):  # (some may belong to a chip that gives a computer more of them)
    for p in pins:
        if not isinstance(p, digitalio.DigitalInOut):
            return False
    return True
class Character_LCD_Mono(Character_LCD):
    def __init__(self, reset_dio, enable_dio, d4_dio, d5_dio, d6_dio, d7_dio, columns, lines, backlight_pin=None, backlight_inverted=False):
        self.backlight_pin, self.backlight_inverted, self._lit = backlight_pin, backlight_inverted, False
        if backlight_pin is not None:
            backlight_pin.direction = digitalio.Direction.OUTPUT
            self.backlight = True
        super().__init__(reset_dio, enable_dio, d4_dio, d5_dio, d6_dio, d7_dio, columns, lines)
    @property
    def backlight(self): return self._lit
    @backlight.setter
    def backlight(self, enable):
        self._lit = enable
        self.backlight_pin.value = bool(enable) != self.backlight_inverted
)py", nullptr},
    {"Adafruit_CharLCD", Book::Pi, R"py(
import time
import RPi.GPIO as GPIO
from _lcd16 import Bare
LCD_ROW_OFFSETS = (0, 0x40, 0x14, 0x54)
class Adafruit_CharLCD:
    def __init__(self, rs, en, d4, d5, d6, d7, cols, lines, backlight=None, invert_polarity=True, enable_pwm=False, gpio=None, pwm=None, initial_backlight=1.0):
        GPIO.setmode(GPIO.BCM)
        for p in (rs, en, d4, d5, d6, d7):
            GPIO.setup(p, GPIO.OUT)
        self._cols, self._lines, self._backlight, self._blpol, self._pwm = cols, lines, backlight, not invert_polarity, None
        self._c = Bare(rs, en, (d4, d5, d6, d7), cols, lines)
        if backlight is not None:
            GPIO.setup(backlight, GPIO.OUT)
            if enable_pwm:
                self._pwm = GPIO.PWM(backlight, 1000)
                self._pwm.start(self._duty(initial_backlight))
            else:
                GPIO.output(backlight, self._blpol if initial_backlight else not self._blpol)
        for v in (0x33, 0x32, 0x0c, 0x28, 6):
            self.write8(v)
        self.clear()
    def _duty(self, share):
        share = 100 * max(0.0, min(1.0, share))
        return share if self._blpol else 100 - share
    def write8(self, value, char_mode=False):
        time.sleep(0.001)
        self._c.tell(value, 1 if char_mode else 0)
    def home(self):
        self.write8(2)
        time.sleep(0.003)
    def clear(self):
        self.write8(1)
        time.sleep(0.003)
    def set_cursor(self, col, row): self.write8(0x80 | col + LCD_ROW_OFFSETS[min(row, self._lines - 1)])
    def _show(self, bit, on):
        self._c.shown = self._c.shown | bit if on else self._c.shown & ~bit
        self.write8(8 | self._c.shown)
    def enable_display(self, enable): self._show(4, enable)
    def show_cursor(self, show): self._show(2, show)
    def blink(self, blink): self._show(1, blink)
    def move_left(self): self.write8(0x18)
    def move_right(self): self.write8(0x1c)
    def _enter(self, bit, on):
        self._c.way = self._c.way | bit if on else self._c.way & ~bit
        self.write8(4 | self._c.way)
    def set_left_to_right(self): self._enter(2, True)
    def set_right_to_left(self): self._enter(2, False)
    def autoscroll(self, autoscroll): self._enter(1, autoscroll)
    def message(self, text):
        line = 0
        for c in text:
            if c == "\n":
                line += 1
                self.set_cursor(0 if self._c.way & 2 else self._cols - 1, line)
            else:
                self.write8(ord(c), True)
    def set_backlight(self, backlight):
        if self._backlight is None:
            return
        if self._pwm:
            self._pwm.ChangeDutyCycle(self._duty(backlight))
        else:
            GPIO.output(self._backlight, self._blpol if backlight else not self._blpol)
    def create_char(self, location, pattern):
        self.write8(0x40 | (location & 7) << 3)
        for k in range(8):
            self.write8(pattern[k], True)
)py", nullptr},

    // ---- MicroPython
    {"gpio_lcd", Book::Micro, R"py(
import _wires, time
from lcd_api import LcdApi
from _lcd16 import Bare
class GpioLcd(LcdApi):
    def __init__(self, rs_pin, enable_pin, d0_pin=None, d1_pin=None, d2_pin=None, d3_pin=None, d4_pin=None, d5_pin=None, d6_pin=None, d7_pin=None,
                 rw_pin=None, backlight_pin=None, num_lines=2, num_columns=16):
        low, high = (d0_pin, d1_pin, d2_pin, d3_pin), (d4_pin, d5_pin, d6_pin, d7_pin)
        if None in high:
            low, high = (None,), low  # (the first four that are named are D4 to D7)
        data = high if None in low else low + high
        self.rs_pin, self.enable_pin, self.rw_pin, self.backlight_pin = rs_pin, enable_pin, rw_pin, backlight_pin
        self._4bit = len(data) == 4
        self._c = Bare(_wires.number(rs_pin), _wires.number(enable_pin), [_wires.number(p) for p in data], num_columns, num_lines, 255 if rw_pin is None else _wires.number(rw_pin))
        if backlight_pin is not None:
            _wires.output(_wires.number(backlight_pin), 0)
        time.sleep_ms(20)
        for pause in (5, 1, 1):
            self.hal_write_init_nibble(0x30)
            time.sleep_ms(pause)
        self.hal_write_init_nibble(0x20 if self._4bit else 0x30)
        time.sleep_ms(1)
        super().__init__(num_lines, num_columns)
        self.hal_write_command((0x20 if self._4bit else 0x30) | (8 if num_lines > 1 else 0))
    def hal_write_init_nibble(self, nibble): self._c.put(nibble >> 4 if self._4bit else nibble)
    def hal_backlight_on(self): self._lamp(1)
    def hal_backlight_off(self): self._lamp(0)
    def _lamp(self, on):
        if self.backlight_pin is not None:
            _wires.output(_wires.number(self.backlight_pin), on)
    def hal_write_command(self, cmd):
        self._c.command(cmd)
        if cmd <= 3:
            time.sleep_ms(5)
    def hal_write_data(self, data): self._c.write(data & 255)
)py", nullptr},
    {"nodemcu_gpio_lcd", Book::Micro, "from gpio_lcd import GpioLcd\n", nullptr},

    // ---- Arduino
    {"LiquidCrystal.h", Book::Sketch, R"py(
import _wires, time
from _sketch import Print, UNO
PAUSE = 0.000078 if UNO else 0.0001  # s: 100 us, but there an Uno reads these lines for the rest of them
class LiquidCrystal(Print):
    def __init__(self, rs, *more):
        rw = len(more) in (6, 10)
        self.rs, self.rw, self.e, self.data = rs, more[0] if rw else 255, more[rw], more[rw + 1:]
        self.function = 0x10 if len(self.data) > 4 else 0
        _wires.panel((rs, self.rw, self.e) + self.data)
        self.begin(16, 1)
    def begin(self, cols, rows, size=0):
        if rows > 1:
            self.function |= 8
        self.rows = rows
        self.setRowOffsets(0, 0x40, cols, 0x40 + cols)
        if size and rows == 1:
            self.function |= 4
        for p in (self.rs, self.rw, self.e) + self.data:
            if p != 255:
                _wires.output(p, 0)
        time.sleep(0.000848 if UNO else 0.05)  # (50000 us are too much for an Uno's delayMicroseconds)
        if self.function & 0x10:
            for pause in (0.0045, 0.00015, 0):
                self.command(0x20 | self.function)
                time.sleep(pause)
        else:
            for half, pause in ((3, 0.0045), (3, 0.0045), (3, 0.00015), (2, 0)):
                self.put(half)
                time.sleep(pause)
        self.command(0x20 | self.function)
        self.shown, self.way = 4, 2
        self.command(0x0c)
        self.clear()
        self.command(6)
    def put(self, v):
        for p in self.data:
            _wires.output(p, v & 1)
            v >>= 1
        e = self.e
        _wires.output(e, 0)
        time.sleep(0.000001)
        _wires.output(e, 1)
        time.sleep(0.000001)
        _wires.output(e, 0)
        time.sleep(PAUSE)
    def tell(self, v, letter):
        _wires.output(self.rs, letter)
        if self.rw != 255:
            _wires.output(self.rw, 0)
        if self.function & 0x10:
            self.put(v)
        else:
            self.put(v >> 4)
            self.put(v)
    def command(self, v):
        self.tell(v, 0)
    def send(self, b):
        for v in b:
            self.tell(v, 1)
        return len(b)
    def setRowOffsets(self, *at):
        self.at = [a & 255 for a in at]
    def clear(self):
        self.command(1)
        time.sleep(0.002)
    def home(self):
        self.command(2)
        time.sleep(0.002)
    def setCursor(self, col, row):
        self.command(0x80 | col + self.at[min(row, 3, self.rows - 1)])
    def show(self, bit, on):
        self.shown = self.shown | bit if on else self.shown & ~bit
        self.command(8 | self.shown)
    def enter(self, bit, on):
        self.way = self.way | bit if on else self.way & ~bit
        self.command(4 | self.way)
    def display(self): self.show(4, True)
    def noDisplay(self): self.show(4, False)
    def cursor(self): self.show(2, True)
    def noCursor(self): self.show(2, False)
    def blink(self): self.show(1, True)
    def noBlink(self): self.show(1, False)
    def scrollDisplayLeft(self): self.command(0x18)
    def scrollDisplayRight(self): self.command(0x1c)
    def leftToRight(self): self.enter(2, True)
    def rightToLeft(self): self.enter(2, False)
    def autoscroll(self): self.enter(1, True)
    def noAutoscroll(self): self.enter(1, False)
    def createChar(self, n, rows):
        self.command(0x40 | (n & 7) << 3)
        self.send([rows[k] & 255 for k in range(8)])
)py", R"h(
#include <Print.h>
#define LCD_CLEARDISPLAY 0x01
#define LCD_RETURNHOME 0x02
#define LCD_ENTRYMODESET 0x04
#define LCD_DISPLAYCONTROL 0x08
#define LCD_CURSORSHIFT 0x10
#define LCD_FUNCTIONSET 0x20
#define LCD_SETCGRAMADDR 0x40
#define LCD_SETDDRAMADDR 0x80
#define LCD_ENTRYRIGHT 0x00
#define LCD_ENTRYLEFT 0x02
#define LCD_ENTRYSHIFTINCREMENT 0x01
#define LCD_ENTRYSHIFTDECREMENT 0x00
#define LCD_DISPLAYON 0x04
#define LCD_DISPLAYOFF 0x00
#define LCD_CURSORON 0x02
#define LCD_CURSOROFF 0x00
#define LCD_BLINKON 0x01
#define LCD_BLINKOFF 0x00
#define LCD_DISPLAYMOVE 0x08
#define LCD_CURSORMOVE 0x00
#define LCD_MOVERIGHT 0x04
#define LCD_MOVELEFT 0x00
#define LCD_8BITMODE 0x10
#define LCD_4BITMODE 0x00
#define LCD_2LINE 0x08
#define LCD_1LINE 0x00
#define LCD_5x10DOTS 0x04
#define LCD_5x8DOTS 0x00
class LiquidCrystal : public Print {
public:
  LiquidCrystal(uint8_t rs, uint8_t enable, uint8_t d0, uint8_t d1, uint8_t d2, uint8_t d3, uint8_t d4, uint8_t d5, uint8_t d6, uint8_t d7);
  LiquidCrystal(uint8_t rs, uint8_t rw, uint8_t enable, uint8_t d0, uint8_t d1, uint8_t d2, uint8_t d3, uint8_t d4, uint8_t d5, uint8_t d6, uint8_t d7);
  LiquidCrystal(uint8_t rs, uint8_t rw, uint8_t enable, uint8_t d0, uint8_t d1, uint8_t d2, uint8_t d3);
  LiquidCrystal(uint8_t rs, uint8_t enable, uint8_t d0, uint8_t d1, uint8_t d2, uint8_t d3);
  void begin(uint8_t cols, uint8_t rows, uint8_t charsize = LCD_5x8DOTS);
  void clear();
  void home();
  void noDisplay();
  void display();
  void noBlink();
  void blink();
  void noCursor();
  void cursor();
  void scrollDisplayLeft();
  void scrollDisplayRight();
  void leftToRight();
  void rightToLeft();
  void autoscroll();
  void noAutoscroll();
  void setRowOffsets(int row1, int row2, int row3, int row4);
  void createChar(uint8_t location, const uint8_t* charmap);
  void setCursor(uint8_t col, uint8_t row);
  void command(uint8_t value);
};
)h"},
};

}  // namespace

const std::vector<Book>& letterBooks() { return kBooks; }

}  // namespace ckt
