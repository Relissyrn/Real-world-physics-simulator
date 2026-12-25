// =============================================================================
//  circuit/books_serial.cpp  -  serial ports: the libraries
// =============================================================================
//  pyserial for the Raspberry Pi, the further ports of sketches (Serial1, Serial2 and
//  SoftwareSerial), and what reads the sentences of a GPS receiver. All of them stand
//  on _wires.uart() (serial.cpp). The names, parameters and errors are those of the
//  real libraries; what is behind them is written anew for this lab.
// =============================================================================
#include "machine.hpp"

namespace ckt {
namespace {

constexpr int kPi = Book::Pi, kMicro = Book::Micro, kHere = Book::Sketch;

const std::vector<Book> kBooks = {
    // ---- pyserial
    {"serial", kPi, R"py(
import time, _wires
VERSION = __version__ = "3.5"
PARITY_NONE, PARITY_EVEN, PARITY_ODD, PARITY_MARK, PARITY_SPACE = "N", "E", "O", "M", "S"
STOPBITS_ONE, STOPBITS_ONE_POINT_FIVE, STOPBITS_TWO = 1, 1.5, 2
FIVEBITS, SIXBITS, SEVENBITS, EIGHTBITS = 5, 6, 7, 8
class SerialException(OSError): pass
class SerialTimeoutException(SerialException): pass
class PortNotOpenError(SerialException):
    def __init__(self):
        super().__init__("Attempting to use a port that is not open")
portNotOpenError = PortNotOpenError()
PORTS = ("/dev/serial0", "/dev/ttyAMA0", "/dev/ttyS0")
FOREVER = 1e9
class Serial:
    def __init__(self, port=None, baudrate=9600, bytesize=8, parity="N", stopbits=1, timeout=None, xonxoff=False, rtscts=False,
                 write_timeout=None, dsrdtr=False, inter_byte_timeout=None, exclusive=None):
        self._raw = None
        self.is_open = False
        self._port = port
        self.name = port
        self._baud, self._size, self._parity, self._stop = baudrate, bytesize, parity, stopbits
        self._limit, self._wlimit = timeout, write_timeout
        self.inter_byte_timeout = inter_byte_timeout
        self.xonxoff, self.rtscts, self.dsrdtr = xonxoff, rtscts, dsrdtr
        self.rts = self.dtr = True
        self._frame()
        if port is not None:
            self.open()
    def _frame(self):
        if isinstance(self._baud, str) or int(self._baud) < 0:
            raise ValueError("Not a valid baudrate: %r" % (self._baud,))
        if self._size not in (5, 6, 7, 8):
            raise ValueError("Not a valid byte size: %r" % (self._size,))
        if self._parity not in ("N", "E", "O", "M", "S"):
            raise ValueError("Not a valid parity: %r" % (self._parity,))
        if self._parity in ("M", "S"):
            raise NotImplementedError("PARITY_MARK and PARITY_SPACE are not simulated")
        if self._stop not in (1, 1.5, 2):
            raise ValueError("Not a valid stop bit size: %r" % (self._stop,))
        for t in (self._limit, self._wlimit):
            if t is not None and t < 0:
                raise ValueError("Not a valid timeout: %r" % (t,))
        return self._size | {"N": 0, "O": 1, "E": 2}[self._parity] << 4 | (1 if self._stop == 1 else 2) << 8
    def _again(self):
        frame = self._frame()
        if self._raw:
            self._raw._speed(self._baud, frame)
    def open(self):
        if self._port is None:
            raise SerialException("Port must be configured before it can be used.")
        if self.is_open:
            raise SerialException("Port is already open.")
        if self._port not in PORTS:
            raise SerialException(2, "could not open port %s: [Errno 2] No such file or directory: '%s' (the lab has the port at GPIO14 and GPIO15: /dev/serial0)" % (self._port, self._port))
        self._raw = _wires.uart(0, 14, 15, self._baud, self._frame(), 4096, 4095)
        self.is_open = True
    def close(self):
        if self.is_open:
            self._raw._shut()
            self._raw = None
            self.is_open = False
    def isOpen(self): return self.is_open
    def __enter__(self):
        if self._port is not None and not self.is_open:
            self.open()
        return self
    def __exit__(self, *e): self.close()
    def _on(self):
        if self._raw is None:
            raise PortNotOpenError()
        return self._raw
    @property
    def port(self): return self._port
    @port.setter
    def port(self, p):
        was = self.is_open
        self.close()
        self._port = self.name = p
        if was:
            self.open()
    @property
    def baudrate(self): return self._baud
    @baudrate.setter
    def baudrate(self, v):
        self._baud = v
        self._again()
    @property
    def bytesize(self): return self._size
    @bytesize.setter
    def bytesize(self, v):
        self._size = v
        self._again()
    @property
    def parity(self): return self._parity
    @parity.setter
    def parity(self, v):
        self._parity = v
        self._again()
    @property
    def stopbits(self): return self._stop
    @stopbits.setter
    def stopbits(self, v):
        self._stop = v
        self._again()
    @property
    def timeout(self): return self._limit
    @timeout.setter
    def timeout(self, v):
        self._limit = v
        self._again()
    @property
    def write_timeout(self): return self._wlimit
    @write_timeout.setter
    def write_timeout(self, v):
        self._wlimit = v
        self._again()
    @property
    def in_waiting(self): return self._on()._there()
    @property
    def out_waiting(self): return self._on()._waits()
    def inWaiting(self): return self.in_waiting
    def read(self, size=1):
        wait = FOREVER if self._limit is None else self._limit
        gap = -1 if self.inter_byte_timeout is None else self.inter_byte_timeout
        return self._on()._take(size, wait, gap)
    def read_until(self, expected=b"\n", size=None):
        raw = self._on()
        wait = FOREVER if self._limit is None else self._limit
        end = time.monotonic() + wait
        line = bytearray()
        while not line.endswith(expected) and (size is None or len(line) < size):
            b = raw._take(1 << 20 if size is None else size - len(line), max(0, end - time.monotonic()), -1, expected[-1])
            if not b:
                break
            line += b
        return bytes(line)
    def readline(self, size=-1):
        # (io's own: each byte has the whole time)
        n = 1 << 20 if size is None or size < 0 else size
        wait = FOREVER if self._limit is None else self._limit
        return self._on()._take(n, wait, wait, 10)
    def readlines(self, hint=-1):
        if self._limit is None:
            raise SerialException("readlines() needs a timeout: without one it would never end")
        all = []
        while True:
            line = self.readline()
            if not line:
                return all
            all.append(line)
    def readinto(self, b):
        data = self.read(len(b))
        b[:len(data)] = data
        return len(data)
    def read_all(self): return self.read(self.in_waiting)
    def __iter__(self): return self
    def __next__(self):
        line = self.readline()
        if not line:
            raise StopIteration
        return line
    def write(self, data):
        raw = self._on()
        if isinstance(data, str):
            raise TypeError("unicode strings are not supported, please encode to bytes: %r" % (data,))
        if self._wlimit is not None and self._wlimit > 0 and raw._waits() + len(data) - 4096 > self._wlimit * self._baud / 10:
            raise SerialTimeoutException("Write timeout")
        return raw._send(bytes(data))
    def writelines(self, lines):
        for line in lines:
            self.write(line)
    def flush(self): self._on()._done()
    def reset_input_buffer(self): self._on()._drop()
    def reset_output_buffer(self): self._on()
    def flushInput(self): self.reset_input_buffer()
    def flushOutput(self): self.reset_output_buffer()
    def send_break(self, duration=0.25):
        self._on()._break(duration)
        time.sleep(duration)
    def readable(self): return True
    def writable(self): return True
    def __repr__(self):
        return "Serial<id=0x7f8a1c50, open=%r>(port=%r, baudrate=%r, bytesize=%r, parity=%r, stopbits=%r, timeout=%r, xonxoff=%r, rtscts=%r, dsrdtr=%r)" % (
            self.is_open, self._port, self._baud, self._size, self._parity, self._stop, self._limit, self.xonxoff, self.rtscts, self.dsrdtr)
)py", nullptr},
    {"serial.tools.list_ports", kPi, R"py(
class ListPortInfo:
    def __init__(self, device):
        self.device, self.name = device, device[5:]
        self.description, self.hwid = self.name, "3f201000.serial"
    def __str__(self): return self.device + " - " + self.description
    def __getitem__(self, k): return (self.device, self.description, self.hwid)[k]
def comports(include_links=False):
    return [ListPortInfo("/dev/ttyAMA0")]
)py", nullptr},
    {"serial.tools", kPi, "", nullptr},

    // ---- The ports of sketches
    {"_serial", kHere, R"py(
import _wires
from _sketch import Stream, BOARD, UNO
PINS = ((1, 3), (27, 26), (25, 4)) if BOARD == "ESP32" else ((0, 1), (0, 1), (8, 9))
ALLOWED = ((0, 12, 16, 28), (4, 8, 20, 24))
class Port(Stream):
    raw = None
    name = "Serial1"
    def wires(self):
        if self.raw is None:
            raise RuntimeError(self.name + ".begin(9600) is missing: before it nobody drives or hears its pins")
        return self.raw
    def send(self, b): return self.wires()._send(b)
    def available(self): return self.wires()._there()
    def read(self, buffer=None, n=0):
        if buffer is None:
            b = self.wires()._take(1)
            return b[0] if b else -1
        b = self.wires()._take(n)
        for k in range(len(b)):
            buffer[k] = b[k]
        return len(b)
    def peek(self): return self.wires()._peek()
    def next(self, take=True):
        wait = self.patience / 1000
        if not take:
            return self.wires()._peek(wait)
        b = self.wires()._take(1, wait)
        return b[0] if b else -1
    def flush(self): self.wires()._done()
    def end(self):
        if self.raw:
            self.raw._shut()
        self.raw = None
    def availableForWrite(self): return self.wires()._fits()
    def __bool__(self): return self.raw is not None
class HardwareSerial(Port):
    room = 256 if BOARD == "ESP32" else 32
    def __init__(self, port=0):
        if not 0 <= port <= 2:
            raise RuntimeError("the serial ports are 0, 1 and 2")
        self.port = port
        self.name = "Serial" + str(port)
        self.tx, self.rx = PINS[port]
    def begin(self, baud=115200, frame=0x108, rx=-1, tx=-1):
        if rx >= 0:
            self.rx = rx
        if tx >= 0:
            self.tx = tx
        self.end()
        self.raw = _wires.uart(self.port, self.tx, self.rx, baud, frame, 128, self.room)
    def setPins(self, rx, tx):
        self.rx, self.tx = rx if rx >= 0 else self.rx, tx if tx >= 0 else self.tx
        return True
    def illegal(self, pin, more, name):
        if pin - more not in ALLOWED[self.port - 1]:
            raise RuntimeError("FATAL: Attempting to set %s.%s to illegal pin %d" % (self.name, name, pin))
        if self.raw:
            raise RuntimeError("FATAL: Attempting to set %s.%s while running" % (self.name, name))
    def setTX(self, pin):
        self.illegal(pin, 0, "TX")
        self.tx = pin
        return True
    def setRX(self, pin):
        self.illegal(pin, 1, "RX")
        self.rx = pin
        return True
    def setFIFOSize(self, n):
        self.room = n
        return n > 0 and self.raw is None
    def setRxBufferSize(self, n):
        self.room = max(129, n)
        return self.room
    def updateBaudRate(self, baud): self.wires()._speed(baud)
Serial1 = HardwareSerial(1)
Serial2 = HardwareSerial(2)
# One that the processor does itself: of several only one listens, and while it sends it hears nothing
class SoftwareSerial(Port):
    now = [None]
    def __init__(self, rx, tx=-1, inverse=False):
        if inverse:
            raise RuntimeError("a serial port with inverse logic is not simulated")
        self.name = "the SoftwareSerial"
        self.rx, self.tx = rx, tx
    def begin(self, baud, frame=0x108, rx=-1, tx=-1):
        if self.isListening():
            self.stopListening()
        elif self.now[0]:
            self.now[0].stopListening()
        self.rx, self.tx = rx if rx >= 0 else self.rx, tx if tx >= 0 else self.tx
        if self.raw:
            self.raw._shut()
        self.raw = _wires.uart(3, self.tx, self.rx, baud, frame, 1, 63, True)
        self.now[0] = self
        self.raw._drop()
    def isListening(self): return self.now[0] is self
    def stopListening(self):
        if self.now[0] is not self:
            return False
        self.raw._listen(False)
        self.now[0] = None
        return True
    def listen(self):
        if self.now[0] is self:
            return False
        if self.now[0]:
            self.now[0].stopListening()
        self.wires()._drop()
        self.raw._listen(True)
        self.now[0] = self
        return True
    def available(self): return self.wires()._there() if self.now[0] is self else 0
    def read(self, buffer=None, n=0): return super().read(buffer, n) if self.now[0] is self else -1
    def peek(self): return super().peek() if self.now[0] is self else -1
    def next(self, take=True): return super().next(take) if self.now[0] is self else -1
    def overflow(self): return self.wires()._lost()
    def availableForWrite(self): return 1
    def flush(self): pass
    def end(self):
        self.stopListening()
        super().end()
)py", nullptr},
    {"HardwareSerial.h", kHere, "from _serial import HardwareSerial, Serial1, Serial2\n", R"h(
#include <Stream.h>
class HardwareSerial : public Stream {
public:
  HardwareSerial(int port = 0);
  void begin(unsigned long baud = 115200, uint32_t config = SERIAL_8N1);
#if defined(ESP32)
  void begin(unsigned long baud, uint32_t config, int rx, int tx = -1);
  bool setPins(int rx, int tx);
  size_t setRxBufferSize(size_t bytes);
  void updateBaudRate(unsigned long baud);
#elif !defined(__AVR__)
  bool setTX(int pin);
  bool setRX(int pin);
  bool setFIFOSize(size_t bytes);
#endif
  void end();
  int availableForWrite();
  int read();
  size_t read(uint8_t* buffer, size_t n);
  size_t read(char* buffer, size_t n);
  operator bool();
};
#if !defined(__AVR__)
extern HardwareSerial Serial1;
extern HardwareSerial Serial2;
#endif
)h"},
    {"SoftwareSerial.h", kHere, "from _serial import SoftwareSerial\n", R"h(
#include <Stream.h>
#define SWSERIAL_8N1 SERIAL_8N1
#define SWSERIAL_8E1 SERIAL_8E1
#define SWSERIAL_8O1 SERIAL_8O1
#define SWSERIAL_7E1 SERIAL_7E1
class SoftwareSerial : public Stream {
public:
  SoftwareSerial(uint8_t rx, uint8_t tx, bool inverse = false);
  void begin(long baud);
#if !defined(__AVR__)
  void begin(uint32_t baud, uint32_t config, int rx = -1, int tx = -1);
#endif
  bool listen();
  bool isListening();
  bool stopListening();
  bool overflow();
  void end();
  int availableForWrite();
  int read();
#if !defined(__AVR__)
  size_t read(uint8_t* buffer, size_t n);
#endif
  operator bool();
};
)h"},
};

}  // namespace

const std::vector<Book>& serialBooks() { return kBooks; }

}  // namespace ckt
