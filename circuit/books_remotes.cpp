// =============================================================================
//  circuit/books_remotes.cpp  -  remote controls: more libraries
// =============================================================================
//  For sketches: TinyIRReceiver.hpp and TinyIRSender.hpp, which only know NEC, and
//  IRremoteESP8266 for the ESP32 (IRrecv.h, IRsend.h, IRutils.h). For MicroPython:
//  ir_rx and ir_tx. For a Raspberry Pi: what its system understands by itself, as soon as
//  config.txt says where the receiver is; ir-keytable, ir-ctl, and evdev, which a program
//  reads it with. IRremote itself is in books_infrared.cpp.
//
//  What the flashes mean, and how long they have to be, is in infrared.cpp; _ir measures
//  them and makes them. Here is only what each of the libraries calls it.
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

constexpr int           kHere = Book::Sketch, kMicro = Book::Micro, kPi = Book::Pi;
const std::vector<Book> kBooks = {
    // ---- Arduino: the small ones of IRremote
    {"_infratiny", kHere, R"py(
import _ir
from _infra import IRsend, LIGHT, NEC, NEC2, ONKYO, AGAIN, WRONG
class Heard:
    Address = Command = Flags = 0
    justWritten = False
TinyIRReceiverData = Heard()
own = [None, None, True, [0, 0, 0, 0, 0, 0]]  # its ears, whom it calls, one byte or two for an address, what came last
def _tinySetup(pin, light, short, fn=None):
    own[:3] = [_ir.hearing(pin, LIGHT if light else -1, 100, 160, 50, 0), fn, short]
    return 1
def _came():
    ears, fn, short, last = own
    got = ears.read()
    ears.resume()
    if got is None or got[1]: return
    known, *now, raw = _ir.understand(got[0], *last, 1 << NEC | 1 << NEC2 | 1 << ONKYO)
    if not known: return
    last[:] = now
    d, flags = TinyIRReceiverData, now[5] & AGAIN
    if not flags and short and now[0] == ONKYO: flags = WRONG  # (the second half is not the first one turned round)
    d.Address, d.Command, d.Flags, d.justWritten = now[1], now[2] & 255 if short else now[2], flags, True
    if fn: fn()
def enablePCIInterruptForTinyReceiver():
    own[0].tell(_came)
    own[0].begin()
    return True
initPCIInterruptForTinyReceiver = enablePCIInterruptForTinyReceiver
def disablePCIInterruptForTinyReceiver(): own[0].stop()
def isTinyReceiverIdle(): return own[0].idle()
def TinyReceiverDecode():
    if not TinyIRReceiverData.justWritten: return False  # (and nothing is written then: it may come right now)
    TinyIRReceiverData.justWritten = False
    return True
def printTinyReceiverResultMinimal(to):
    d = TinyIRReceiverData
    to.println("A=0x%X C=0x%X%s%s" % (d.Address, d.Command, " R" if d.Flags & AGAIN else "", " P" if d.Flags & WRONG else ""))
def sendNEC(pin, address, command, n=0, nec2=False): IRsend(pin).say(NEC2 if nec2 else NEC, address, command, n)
def sendExtendedNEC(pin, address, command, n=0, nec2=False): sendNEC(pin, address, command, n, nec2)
def sendNECMinimal(pin, address, command, n=0): sendNEC(pin, address, command, n)
def sendONKYO(pin, address, command, n=0, nec2=False): IRsend(pin).say(ONKYO, address, command, n)
)py", nullptr},
    {"TinyIR.h", kHere, "", R"h(
#include <Print.h>
#define IRDATA_FLAGS_EMPTY 0x00
#define IRDATA_FLAGS_IS_REPEAT 0x01
#define IRDATA_FLAGS_PARITY_FAILED 0x04
)h"},
    {"TinyIRReceiver.h", kHere, R"py(
from _infratiny import _tinySetup, TinyIRReceiverData, initPCIInterruptForTinyReceiver, enablePCIInterruptForTinyReceiver, disablePCIInterruptForTinyReceiver, isTinyReceiverIdle
from _infratiny import TinyReceiverDecode, printTinyReceiverResultMinimal
)py", R"h(
#include <TinyIR.h>
#if !defined(IR_RECEIVE_PIN)
#if defined(IR_INPUT_PIN)
#define IR_RECEIVE_PIN IR_INPUT_PIN
#elif defined(__AVR__)
#define IR_RECEIVE_PIN 2
#else
#define IR_RECEIVE_PIN 15
#endif
#endif
class TinyIRReceiverCallbackDataStruct {
public:
#if defined(USE_EXTENDED_NEC_PROTOCOL) || defined(USE_ONKYO_PROTOCOL)
  uint16_t Address;
#else
  uint8_t Address;
#endif
#if defined(USE_ONKYO_PROTOCOL)
  uint16_t Command;
#else
  uint8_t Command;
#endif
  uint8_t Flags;
  bool justWritten;
};
extern TinyIRReceiverCallbackDataStruct TinyIRReceiverData;
bool initPCIInterruptForTinyReceiver();
bool enablePCIInterruptForTinyReceiver();
void disablePCIInterruptForTinyReceiver();
bool isTinyReceiverIdle();
bool TinyReceiverDecode();
void printTinyReceiverResultMinimal(Print* to);
#if defined(NO_LED_FEEDBACK_CODE)
#define _TINY_LIGHT false
#else
#define _TINY_LIGHT true
#endif
#if defined(USE_ONKYO_PROTOCOL)
#define _TINY_SHORT false
#else
#define _TINY_SHORT true
#endif
int _tinySetup(int pin, bool light, bool small);
int _tinySetup(int pin, bool light, bool small, void (*fn)());
#if defined(USE_CALLBACK_FOR_TINY_RECEIVER)
extern void handleReceivedTinyIRData();
int _tinyReady = _tinySetup(IR_RECEIVE_PIN, _TINY_LIGHT, _TINY_SHORT, handleReceivedTinyIRData);
#else
int _tinyReady = _tinySetup(IR_RECEIVE_PIN, _TINY_LIGHT, _TINY_SHORT);
#endif
)h"},
    {"TinyIRReceiver.hpp", kHere, "", "#include <TinyIRReceiver.h>\n"},
    {"TinyIRSender.hpp", kHere, "from _infratiny import sendNEC, sendExtendedNEC, sendNECMinimal, sendONKYO\n", R"h(
#include <TinyIR.h>
void sendNEC(uint8_t pin, uint8_t address, uint8_t command, uint8_t repeats = 0, bool nec2 = false);
void sendExtendedNEC(uint8_t pin, uint16_t address, uint8_t command, uint8_t repeats = 0, bool nec2 = false);
void sendNECMinimal(uint8_t pin, uint16_t address, uint16_t command, uint16_t repeats = 0);
void sendONKYO(uint8_t pin, uint16_t address, uint16_t command, uint8_t repeats = 0, bool nec2 = false);
)h"},
    // ---- Arduino, ESP32: IRremoteESP8266
    {"_infraesp", kHere, R"py(
import _ir, time
ALL = -1  # 64 ones
# What _ir calls it: its number here
KINDS = {17: 1, 18: 2, 8: 3, 9: 3, 3: 3, 24: 4, 11: 5, 5: 6, 20: 7, 6: 10, 23: 14, 4: 17, 10: 26, 7: 51}
NAMES = {-1: "UNKNOWN", 1: "RC5", 2: "RC6", 3: "NEC", 4: "SONY", 5: "PANASONIC", 6: "JVC", 7: "SAMSUNG", 10: "LG", 14: "SHARP", 17: "DENON", 23: "RC5X", 26: "NEC_LIKE", 30: "RAW", 31: "GLOBALCACHE", 51: "LG2"}
MASK = sum([1 << k for k in KINDS])
turned = _ir.turned
class decode_results:
    decode_type, value, address, command, bits, rawlen, overflow, repeat, rawbuf = -1, 0, 0, 0, 0, 0, False, False, None
class IRrecv:
    def __init__(self, pin, size=100, timeout=15, save=False, timer=0):
        self.pin, self.size, self.timeout, self.save, self.least, self.tolerance, self.ears, self.last = pin, size, timeout, save, 6, 25, None, [0, 0, 0, 0, 0, 0]
    def enableIRIn(self, pullup=False):
        if self.ears is None: self.ears = _ir.hearing(self.pin, -1, self.size, self.timeout * 500, 2, 0)
        self.ears.begin()
        self.ears.resume()
    def disableIRIn(self):
        if self.ears: self.ears.stop()
    pause = disableIRIn
    def resume(self):
        if self.ears: self.ears.resume()
    def getBufSize(self): return self.size
    def setUnknownThreshold(self, n): self.least = n
    def setTolerance(self, percent=25): self.tolerance = min(percent, 100)
    def getTolerance(self): return self.tolerance
    def decode(self, r, save=None, skip=0, floor=0):
        got = self.ears.read() if self.ears else None
        if got is None:
            time.sleep(1e-6)
            return False
        t, full = got
        time.sleep(5e-5)
        known, kind, r.address, r.command, extra, bits, flags, raw = _ir.understand([(x + 12) // 25 for x in t], *self.last, MASK)
        self.last[:] = [kind, r.address, r.command, extra, bits, flags] if known else [0, 0, 0, 0, 0, 0]
        r.rawbuf, r.rawlen, r.overflow, r.repeat = [1] + t[1:], len(t), full, False
        if not known:
            if len(t) // 2 < self.least:
                self.resume()
                return False
            r.decode_type, r.value, r.bits, r.address, r.command = -1, raw & 0xffffffff, len(t) // 2, 0, 0
        else:
            r.decode_type, r.bits = KINDS[kind], bits
            again = flags & 1
            if kind == 8 and again and not raw: r.value, r.bits, r.address, r.command, r.repeat = ALL, 0, 0, 0, True
            elif kind == 17:  # RC5: the field bit is the seventh one of the command
                r.decode_type, r.bits, r.value = (1, 12, raw & 0xfff) if raw & 0x1000 else (23, 13, raw & 0xfff | 0x1000)
            elif kind == 18: r.value, r.address = raw, raw >> 8
            elif kind == 11: r.value = turned(raw, 48); r.address, r.command = r.value >> 32, r.value & 0xffffffff
            elif kind == 6 or kind == 7: r.value, r.address, r.command = raw, raw >> 20, raw >> 4 & 0xffff
            elif kind == 4 or kind == 23:  # the two lowest bits tell them apart; what comes second, turned round, is not understood
                r.value = turned(raw, 15)
                r.decode_type, r.address, r.command = 14 if r.value & 3 == 2 else 17, turned(r.value >> 10, 5), turned(r.value >> 2 & 255, 8)
                if r.value & 1: r.decode_type, r.value, r.bits, r.address, r.command = -1, _ir.understand(t, 0, 0, 0, 0, 0, 0, 0)[7] & 0xffffffff, len(t) // 2, 0, 0
            else:
                r.value, r.repeat = turned(raw, bits), kind == 5 and again != 0
                if kind == 10: r.address = r.command = 0
        if self.save: self.resume()
        return True
# ---- What it writes
def uint64ToString(x, base=10):
    high, low, s = x >> 32 & 0xffffffff, x & 0xffffffff, ""
    while high or low or not s:
        low += high % base << 32
        high, low, s = high // base, low // base, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[low % base] + s
    return s
def serialPrintUint64(x, base=10): print(uint64ToString(x, base), end="")
def typeToString(t, again=False): return NAMES.get(t, "UNKNOWN") + (" (Repeat)" if again else "")
def strToDecodeType(s): return ([k for k, v in NAMES.items() if v == str(s).upper()] + [-1])[0]
def resultToHexidecimal(r): return "0x" + uint64ToString(r.value, 16)
def resultToHumanReadableBasic(r): return "Protocol  : %s\nCode      : %s (%d Bits)\n" % (typeToString(r.decode_type, r.repeat), resultToHexidecimal(r), r.bits)
def getCorrectedRawLength(r): return r.rawlen - 1
def resultToRawArray(r): return [x * 2 for x in r.rawbuf[1:r.rawlen]]
def resultToTimingInfo(r):
    v, s = resultToRawArray(r), "Raw Timing[%d]:\n" % (r.rawlen - 1)
    for k, x in enumerate(v): s += ("-" if k & 1 else "   +") + "%6d" % x + (", " if k + 1 < len(v) else "") + ("\n" if k % 8 == 7 else "")
    return s + "\n"
def resultToSourceCode(r):
    v = resultToRawArray(r)
    s = "uint16_t rawData[%d] = {" % len(v) + "".join([str(x) + (", " if k + 1 < len(v) else "") + (" " if k & 1 else "") for k, x in enumerate(v)]) + "};  // " + typeToString(r.decode_type, r.repeat)
    s += " " + uint64ToString(r.value, 16) + "\n"
    if r.decode_type > 0: s += "uint32_t address = 0x%X;\nuint32_t command = 0x%X;\nuint64_t data = %s;\n" % (r.address, r.command, resultToHexidecimal(r))
    return s
def reverseBits(x, n): return turned(x, n) | x >> n << n
def hasACState(t): return False
def lowLevelSanityCheck(): return 0
def resultAcToString(r): return ""
# ---- And what it sends: (the language, kHz, µs from one beginning to the next, a pause at least) for each of its numbers
SENT = {1: (17, 36, 113778), 23: (17, 36, 113778), 2: (18, 36, 106000), 3: (8, 38, 108000), 4: (24, 40, 45000), 5: (11, 36.7, 163296), 6: (5, 38, 60000), 7: (20, 38, 108080), 10: (6, 38, 108050), 14: (23, 38, 0),
        17: (4, 38, 0), 26: (8, 38, 108000), 51: (7, 38, 108050)}
BITS = {1: 13, 23: 13, 2: 20, 3: 32, 4: 20, 5: 48, 6: 16, 7: 32, 10: 28, 14: 15, 17: 15, 26: 32, 51: 28}
class IRsend:
    def __init__(self, pin, inverted=False, modulated=True): self.pin, self.khz, self.duty, self.plain = pin, 38, 50, not modulated
    def begin(self): time.sleep(0)
    def calibrate(self, hz=38000): return 0
    def enableIROut(self, hz, duty=50): self.khz, self.duty = hz / 1000 if hz > 1000 else hz, duty
    def go(self, us): _ir.send(self.pin, 0 if self.plain else self.khz, 100 if self.plain else self.duty, us, -1, True)
    def mark(self, us):
        self.go([us])
        return int(us * self.khz / 1000)
    def space(self, us): time.sleep(us * 1e-6)
    def ledOff(self): pass
    def raw(self, khz, duty, us, every=0):  # and then it waits, so that the next one does not come too soon
        self.khz, self.duty = khz, duty
        self.go(us)
        if every: self.space(max(0, every - sum(us)))
    def sendRaw(self, buf, n, hz): self.raw(hz / 1000 if hz > 1000 else hz, 50, [x for x in buf[:n]])
    def sendGeneric(self, hm, hs, om, os, zm, zs, fm, gap, *rest):
        every = rest[0] if len(rest) > 6 else 0
        data, bits, hz, high, n, duty = rest[-6:]
        us = [hm, hs] if hm or hs else []
        for k in range(bits):
            if data >> (bits - 1 - k if high else k) & 1: us += [om, os]
            else: us += [zm, zs]
        us.append(fm)
        for k in range(n + 1): self.raw(hz / 1000 if hz > 1000 else hz, duty, us, max(every, sum(us) + gap))
    def send(self, kind, data, bits=0, n=0):
        if kind not in SENT: return False
        (tongue, khz, every), bits = SENT[kind], bits or BITS[kind]
        if kind == 1 or kind == 23:  # the first of 13 bits stands for the second one of the two at its beginning, turned round
            data = (data ^ 0x1000) & 0x1fff if bits >= 13 else data & 0xfff | 0x1000
            bits = 13
        us = _ir.bits(tongue, data, bits, True, kind not in (14, 17))
        again = us[2:] if kind == 6 else _ir.flashes(tongue, 0, 0, 0, 0, 0, True) if kind in (3, 10, 26, 51) else us
        if kind == 14 or kind == 17:  # once as it is, once with what follows the address turned round
            twin = _ir.bits(tongue, data ^ 0x3ff, bits, True, False)
            us = us + [43602] + twin
            again, every = us, sum(us) + 43602
        for k in range(n + 1): self.raw(khz, 25 if kind in (1, 23) else 33 if kind in (2, 4, 6) else 50, us if k == 0 else again, every)
        return True
    def sendNEC(self, data, bits=32, n=0): self.send(3, data, bits, n)
    def sendSony(self, data, bits=20, n=2): self.send(4, data, bits, n)
    sendSony38 = sendSony
    def sendSAMSUNG(self, data, bits=32, n=0): self.send(7, data, bits, n)
    def sendRC5(self, data, bits=13, n=0): self.send(1, data, bits, n)
    def sendRC6(self, data, bits=20, n=0): self.send(2, data, bits, n)
    def sendJVC(self, data, bits=16, n=0): self.send(6, data, bits, n)
    def sendLG(self, data, bits=28, n=0): self.send(10, data, bits, n)
    def sendLG2(self, data, bits=28, n=0): self.send(51, data, bits, n)
    def sendDenon(self, data, bits=15, n=0): self.send(17, data, bits, n)
    def sendSharpRaw(self, data, bits=15, n=0): self.send(14, data, bits, n)
    def sendSharp(self, address, command, bits=15, n=0): self.send(14, self.encodeSharp(address, command, 1, 0, True), bits, n)
    def sendPanasonic64(self, data, bits=48, n=0): self.send(5, data, bits, n)
    def sendPanasonic(self, address, data, bits=48, n=0): self.send(5, address << 32 | data, bits, n)
    def sendGC(self, buf, n):  # Hz, how often, from where on, then the lengths in periods of it
        hz, v = buf[0], [x for x in buf[3:n]]
        for k in range(max(1, buf[1])): self.raw(hz / 1000, 50, [int(x * 1000000 / hz + 0.5) for x in (v if k == 0 else v[buf[2] - 1:])])
    def encodeNEC(self, address, command):
        c = turned(command & 255, 8)
        a = turned(address, 8)
        return (turned(address, 16) << 16 if address > 255 else a << 24 | (a ^ 255) << 16) | c << 8 | c ^ 255
    def encodeSony(self, bits, command, address, extended=0):
        a = address & 31 | (extended & 255) << 5 if bits == 20 else address & (255 if bits == 15 else 31)
        return turned(a << 7 | command & 127, bits)
    def encodeSAMSUNG(self, address, command):
        a, c = turned(address & 255, 8), turned(command & 255, 8)
        return a << 24 | a << 16 | c << 8 | c ^ 255
    def encodeRC5(self, address, command, released=False): return released << 11 | (address & 31) << 6 | command & 63
    def encodeRC5X(self, address, command, released=False): return (command >> 6 & 1) << 12 | self.encodeRC5(address, command, released)
    def toggleRC5(self, data): return data ^ 0x800
    def encodeRC6(self, address, command, mode=20): return (address & 0xfff) << 8 | command & 255
    def toggleRC6(self, data, bits=20): return data ^ (0x8000 if bits == 36 else 0x10000)
    def encodeJVC(self, address, command): return turned(command << 8 | address, 16)
    def encodeLG(self, address, command): return address << 20 | command << 4 | sum([command >> k & 15 for k in (0, 4, 8, 12)]) & 15
    encodeLG2 = encodeLG
    def encodeSharp(self, address, command, expansion=1, check=0, high=False):
        if not high: address, command = turned(address & 31, 5), turned(command & 255, 8)
        return (address & 31) << 10 | (command & 255) << 2 | (expansion & 1) << 1 | check & 1
    def encodePanasonic(self, maker, device, part, function): return maker << 32 | device << 24 | part << 16 | function << 8 | device ^ part ^ function
    def minRepeats(self, kind): return 2 if kind == 4 else 0
    def defaultBits(self, kind): return BITS.get(kind, 0)
)py", nullptr},
    {"IRremoteESP8266.h", kHere, "", R"h(
#if !defined(ESP32)
#error IRremoteESP8266 is made for the ESP8266 and the ESP32. This board takes IRremote.h
#endif
#define _IRREMOTEESP8266_VERSION_STR "2.9.0"
#define _IRREMOTEESP8266_VERSION_MAJOR 2
#define _IRREMOTEESP8266_VERSION_MINOR 9
#define _IRREMOTEESP8266_VERSION_PATCH 0
#define DECODE_HASH true
#define DECODE_NEC true
#define SEND_NEC true
#define DECODE_AC false
enum decode_type_t {
  UNKNOWN = -1, UNUSED = 0, RC5, RC6, NEC, SONY, PANASONIC, JVC, SAMSUNG, WHYNTER, AIWA_RC_T501, LG, SANYO, MITSUBISHI, DISH, SHARP, COOLIX, DAIKIN, DENON, KELVINATOR, SHERWOOD, MITSUBISHI_AC, RCMM, SANYO_LC7461, RC5X,
  GREE, PRONTO, NEC_LIKE, ARGO, TROTEC, NIKAI, RAW, GLOBALCACHE, LG2 = 51
};
const uint16_t kNoRepeat = 0;
const uint16_t kSingleRepeat = 1;
const uint16_t kNECBits = 32;
const uint16_t kSamsungBits = 32;
const uint16_t kSony12Bits = 12;
const uint16_t kSony15Bits = 15;
const uint16_t kSony20Bits = 20;
const uint16_t kSonyMinBits = 12;
const uint16_t kRC5Bits = 12;
const uint16_t kRC5XBits = 13;
const uint16_t kRC6Mode0Bits = 20;
const uint16_t kPanasonicBits = 48;
const uint16_t kJvcBits = 16;
const uint16_t kLgBits = 28;
const uint16_t kDenonBits = 15;
const uint16_t kSharpBits = 15;
const uint16_t kSonyMinRepeat = 2;
)h"},
    {"IRrecv.h", kHere, "from _infraesp import IRrecv, decode_results\n", R"h(
#include <IRremoteESP8266.h>
#define DECODE_RESULTS_RAW_BUFFER 100
const uint16_t kHeader = 2;
const uint16_t kFooter = 2;
const uint16_t kStartOffset = 1;
const uint16_t kRawTick = 2;
const uint16_t kRawBuf = 100;
const uint8_t kTimeoutMs = 15;
const uint16_t kUnknownThreshold = 6;
const uint8_t kTolerance = 25;
const uint8_t kUseDefTol = 255;
const uint64_t kRepeat = 0xFFFFFFFFFFFFFFFFULL;
struct decode_results {
  decode_type_t decode_type;
  uint64_t value;
  uint32_t address;
  uint32_t command;
  uint16_t bits;
  uint16_t* rawbuf;
  uint16_t rawlen;
  bool overflow;
  bool repeat;
};
class IRrecv {
public:
  IRrecv(uint16_t pin, uint16_t bufsize = 100, uint8_t timeout = 15, bool save = false, uint8_t timer = 0);
  void enableIRIn(bool pullup = false);
  void disableIRIn();
  void pause();
  void resume();
  uint16_t getBufSize();
  void setUnknownThreshold(uint16_t length);
  void setTolerance(uint8_t percent = 25);
  uint8_t getTolerance();
  bool decode(decode_results* results, void* save = nullptr, uint8_t skip = 0, uint16_t noise = 0);
};
)h"},
    {"IRsend.h", kHere, "from _infraesp import IRsend\n", R"h(
#include <IRremoteESP8266.h>
const uint8_t kDutyDefault = 50;
const uint8_t kDutyMax = 100;
class IRsend {
public:
  IRsend(uint16_t pin, bool inverted = false, bool modulated = true);
  void begin();
  void enableIROut(uint32_t hz, uint8_t duty = 50);
  int calibrate(uint16_t hz = 38000);
  uint16_t mark(uint16_t us);
  void space(uint32_t us);
  void ledOff();
  void sendRaw(const uint16_t* us, uint16_t n, uint16_t hz);
  void sendGC(uint16_t* code, uint16_t n);
  void sendGeneric(uint16_t headerMark, uint32_t headerSpace, uint16_t oneMark, uint32_t oneSpace, uint16_t zeroMark, uint32_t zeroSpace, uint16_t footerMark, uint32_t gap, uint32_t messageTime, uint64_t data, uint16_t bits, uint16_t hz, bool highFirst, uint16_t repeat, uint8_t duty);
  void sendGeneric(uint16_t headerMark, uint32_t headerSpace, uint16_t oneMark, uint32_t oneSpace, uint16_t zeroMark, uint32_t zeroSpace, uint16_t footerMark, uint32_t gap, uint64_t data, uint16_t bits, uint16_t hz, bool highFirst, uint16_t repeat, uint8_t duty);
  bool send(decode_type_t type, uint64_t data, uint16_t bits, uint16_t repeat = 0);
  void sendNEC(uint64_t data, uint16_t bits = 32, uint16_t repeat = 0);
  void sendSony(uint64_t data, uint16_t bits = 20, uint16_t repeat = 2);
  void sendSony38(uint64_t data, uint16_t bits = 20, uint16_t repeat = 2);
  void sendSAMSUNG(uint64_t data, uint16_t bits = 32, uint16_t repeat = 0);
  void sendRC5(uint64_t data, uint16_t bits = 13, uint16_t repeat = 0);
  void sendRC6(uint64_t data, uint16_t bits = 20, uint16_t repeat = 0);
  void sendJVC(uint64_t data, uint16_t bits = 16, uint16_t repeat = 0);
  void sendLG(uint64_t data, uint16_t bits = 28, uint16_t repeat = 0);
  void sendLG2(uint64_t data, uint16_t bits = 28, uint16_t repeat = 0);
  void sendPanasonic64(uint64_t data, uint16_t bits = 48, uint16_t repeat = 0);
  void sendPanasonic(uint16_t address, uint32_t data, uint16_t bits = 48, uint16_t repeat = 0);
  void sendDenon(uint64_t data, uint16_t bits = 15, uint16_t repeat = 0);
  void sendSharp(uint16_t address, uint16_t command, uint16_t bits = 15, uint16_t repeat = 0);
  void sendSharpRaw(uint64_t data, uint16_t bits = 15, uint16_t repeat = 0);
  uint32_t encodeNEC(uint16_t address, uint16_t command);
  uint32_t encodeSony(uint16_t bits, uint16_t command, uint16_t address, uint16_t extended = 0);
  uint32_t encodeSAMSUNG(uint8_t customer, uint8_t command);
  uint16_t encodeRC5(uint8_t address, uint8_t command, bool released = false);
  uint16_t encodeRC5X(uint8_t address, uint8_t command, bool released = false);
  uint64_t toggleRC5(uint64_t data);
  uint64_t encodeRC6(uint32_t address, uint8_t command, uint16_t mode = 20);
  uint64_t toggleRC6(uint64_t data, uint16_t bits = 20);
  uint16_t encodeJVC(uint8_t address, uint8_t command);
  uint32_t encodeLG(uint16_t address, uint16_t command);
  uint32_t encodeSharp(uint16_t address, uint16_t command, uint16_t expansion = 1, uint16_t check = 0, bool highFirst = false);
  uint64_t encodePanasonic(uint16_t maker, uint8_t device, uint8_t subdevice, uint8_t function);
  uint16_t minRepeats(decode_type_t type);
  uint16_t defaultBits(decode_type_t type);
};
)h"},
    {"IRutils.h", kHere, R"py(
from _infraesp import uint64ToString, serialPrintUint64, typeToString, strToDecodeType, resultToHexidecimal, resultToHumanReadableBasic, resultToTimingInfo, resultToSourceCode, getCorrectedRawLength
from _infraesp import resultToRawArray, reverseBits, hasACState, lowLevelSanityCheck
)py", R"h(
#include <IRrecv.h>
String uint64ToString(uint64_t x, uint8_t base = 10);
void serialPrintUint64(uint64_t x, uint8_t base = 10);
String typeToString(decode_type_t type, bool repeat = false);
decode_type_t strToDecodeType(const char* name);
String resultToHexidecimal(decode_results* results);
String resultToHumanReadableBasic(decode_results* results);
String resultToTimingInfo(decode_results* results);
String resultToSourceCode(decode_results* results);
uint16_t getCorrectedRawLength(decode_results* results);
uint16_t* resultToRawArray(decode_results* results);
uint64_t reverseBits(uint64_t x, uint16_t bits);
bool hasACState(decode_type_t type);
namespace irutils {
int lowLevelSanityCheck();
}
)h"},
    {"IRac.h", kHere, "from _infraesp import resultAcToString\n", R"h(
#include <IRrecv.h>
namespace IRAcUtils {
String resultAcToString(decode_results* results);
}
)h"},
    {"IRtext.h", kHere, "", R"h(
#define D_STR_UNKNOWN "UNKNOWN"
#define D_STR_PROTOCOL "Protocol"
#define D_STR_CODE "Code"
#define D_STR_BITS "Bits"
#define D_STR_REPEAT "Repeat"
#define D_STR_LIBRARY "Library"
#define D_STR_TIMESTAMP "Timestamp"
#define D_STR_MESGDESC "Mesg Desc."
#define D_STR_TOLERANCE "Tolerance"
#define D_STR_IRRECVDUMP_STARTUP "IRrecvDump is now running and waiting for IR input on Pin %d"
#define D_WARN_BUFFERFULL "WARNING: IR code is too big for buffer (>= %d). This result shouldn't be trusted until this is resolved. Edit & increase `kCaptureBufferSize`."
)h"},
    // ---- MicroPython: ir_rx
    {"ir_rx", kMicro, R"py(
import _ir
class IR_RX:
    Timer_id = -1
    REPEAT, BADSTART, BADBLOCK, BADREP, OVERRUN, BADDATA, BADADDR = -1, -2, -3, -4, -5, -6, -7
    def __init__(self, pin, nedges, tblock, callback, *args):
        self._pin, self._nedges, self._tblock, self.callback, self.args = pin, nedges, tblock, callback, args
        self._errf = lambda _: None
        self.verbose = False
        self._times, self.edge, self._last = [0] * (nedges + 1), 0, [0, 0, 0, 0, 0, 0]
        pin.init(pin.IN)
        self._ears = _ir.hearing(pin, -1, 400, 2500, 4, 0)
        self._ears.tell(self._there)
        self._ears.begin()
    def _there(self):  # one block: when each of its edges came, in us
        got = self._ears.read()
        self._ears.resume()
        if got is None: return
        t, all = 0, got[0]
        self._ticks = [(x * 2 + 12) // 25 for x in all]
        self.edge = len(all)
        self._times[0] = 0
        for k in range(1, min(len(all), self._nedges + 1)):
            t += all[k] * 4
            self._times[k] = t
        self.decode(None)
    def _know(self, *tongues):  # (language, address, command, extra, bits, flags, raw), or None
        if self.edge > self._nedges: raise RuntimeError(self.OVERRUN)
        known, *now = _ir.understand(self._ticks, *self._last, sum([1 << t for t in tongues]))
        if not known: return None
        self._last[:] = now[:6]
        return now
    def do_callback(self, cmd, addr, ext, thresh=0):
        self.edge = 0
        if cmd >= thresh: self.callback(cmd, addr, ext, *self.args)
        else: self._errf(cmd)
    def error_function(self, func): self._errf = func
    def close(self): self._ears.stop()
    def _odd(self, *tongues): _ir.understand(self._ticks, 0, 0, 0, 0, 0, 0, sum([1 << t for t in tongues]))  # (the lab then knows whose language it was)
)py", nullptr},
    {"ir_rx.nec", kMicro, R"py(
from ir_rx import IR_RX
class NEC_ABC(IR_RX):
    def __init__(self, pin, extended, samsung, callback, *args):
        super().__init__(pin, 68, 80, callback, *args)
        self._extended, self._addr, self._leader = extended, 0, 2500 if samsung else 4000
    def decode(self, _):
        cmd = addr = 0
        try:
            if self.edge > 68: raise RuntimeError(self.OVERRUN)
            t = self._times
            if self.edge < 3 or t[1] < self._leader: raise RuntimeError(self.BADSTART)
            pause = t[2] - t[1]
            if pause > 3000:  # a whole message
                if self.edge < 68: raise RuntimeError(self.BADBLOCK)
                val = 0
                for k in range(3, 67, 2): val = val >> 1 | (0x80000000 if t[k + 1] - t[k] > 1120 else 0)
            elif pause > 1700:
                cmd = self.REPEAT if self.edge == 4 else self.BADREP
                raise RuntimeError(cmd)
            else: raise RuntimeError(self.BADSTART)
            addr, cmd = val & 0xff, val >> 16 & 0xff
            if cmd != (val >> 24) ^ 0xff: raise RuntimeError(self.BADDATA)
            if addr != (val >> 8 & 0xff) ^ 0xff:
                if not self._extended: raise RuntimeError(self.BADADDR)
                addr |= val & 0xff00
            self._addr = addr
        except RuntimeError as e:
            cmd = e.args[0]
            addr = self._addr if cmd == self.REPEAT else 0
            if cmd != self.REPEAT: self._odd(8, 9, 10, 20) if self._leader < 4000 else self._odd(8, 9, 10)
        self.do_callback(cmd, addr, 0, self.REPEAT)
class NEC_8(NEC_ABC):
    def __init__(self, pin, callback, *args): super().__init__(pin, False, False, callback, *args)
class NEC_16(NEC_ABC):
    def __init__(self, pin, callback, *args): super().__init__(pin, True, False, callback, *args)
class SAMSUNG(NEC_ABC):
    def __init__(self, pin, callback, *args): super().__init__(pin, True, True, callback, *args)
)py", nullptr},
    {"ir_rx.sony", kMicro, R"py(
from ir_rx import IR_RX
class SONY_ABC(IR_RX):
    def __init__(self, pin, bits, callback, *args):
        super().__init__(pin, 2 + bits * 2, {12: 28, 15: 34, 20: 40}[bits], callback, *args)
        self._addr, self._bits = 0, 20
    def decode(self, _):
        cmd = addr = ext = 0
        try:
            t, n = self._times, self.edge
            if n > 42: raise RuntimeError(self.OVERRUN)
            if n < 2 or not 1800 < t[1] < 3000: raise RuntimeError(self.BADSTART)
            bits = (n - 2) // 2
            if bits not in (12, 15, 20): raise RuntimeError(self.BADBLOCK)
            val = 0
            for k in range(bits):
                if t[2 * k + 3] - t[2 * k + 2] > 900: val |= 1 << k
            cmd, addr = val & 0x7f, val >> 7
            if bits == 20: addr, ext = addr & 0x1f, val >> 12
        except RuntimeError as e: cmd = e.args[0]
        self.do_callback(cmd, addr, ext)
class SONY_12(SONY_ABC):
    def __init__(self, pin, callback, *args): super().__init__(pin, 20, callback, *args)
SONY_15 = SONY_20 = SONY_12
)py", nullptr},
    {"ir_rx.philips", kMicro, R"py(
from ir_rx import IR_RX
class _Philips(IR_RX):
    def decode(self, _):
        cmd = addr = ctrl = 0
        try:
            if self.edge < self._least: raise RuntimeError(self.BADSTART)
            now = self._know(self._tongue)
            if now is None: raise RuntimeError(self.BADBLOCK)
            addr, cmd, ctrl = now[1], now[2], now[5] >> 3 & 1
        except RuntimeError as e: cmd = e.args[0]
        self.do_callback(cmd, addr, ctrl)
class RC5_IR(_Philips):
    _tongue, _least = 17, 14
    def __init__(self, pin, callback, *args): super().__init__(pin, 28, 30, callback, *args)
class RC6_M0(_Philips):
    _tongue, _least = 18, 22
    def __init__(self, pin, callback, *args): super().__init__(pin, 44, 30, callback, *args)
)py", nullptr},
    {"ir_rx.print_error", kMicro, R"py(
from ir_rx import IR_RX
_errors = {IR_RX.BADSTART: "Invalid start pulse", IR_RX.BADBLOCK: "Error: bad block", IR_RX.BADREP: "Error: repeat", IR_RX.OVERRUN: "Error: overrun", IR_RX.BADDATA: "Error: invalid data", IR_RX.BADADDR: "Error: invalid address"}
def print_error(data):
    if data in _errors: print(_errors[data])
    else: print("Unknown error code:", data)
)py", nullptr},
    {"ir_rx.acquire", kMicro, R"py(
import _ir, time
from machine import Pin
from sys import platform
_NAMES = {3: "NEC", 8: "NEC", 9: "NEC", 10: "NEC", 17: "Philips RC-5", 18: "Philips RC-6 mode 0", 20: "Samsung", 23: "Sharp", 5: "JVC", 6: "LG"}
class IR_GET:
    def __init__(self, pin, nedges=100, twait=100, display=True):
        self.display, self.data = display, None
        pin.init(pin.IN)
        self._ears = _ir.hearing(pin, -1, nedges, twait * 250, 4, 0)
        self._ears.begin()
    def acquire(self):
        got = None
        while got is None:
            time.sleep_ms(5)
            got = self._ears.read()
        self._ears.resume()
        self.data = [x * 4 for x in got[0][1:]]
        if self.display:
            for k, x in enumerate(self.data): print("{:3d} {:5d}".format(k, x))
            print()
            known, tongue, a, c, extra, bits, flags, raw = _ir.understand([(x * 2 + 12) // 25 for x in got[0]], 0, 0, 0, 0, 0, 0)
            print("Sony %dbit" % bits if tongue == 24 else _NAMES.get(tongue, "Unknown protocol start %d %d" % tuple((self.data + [0, 0])[:2])))
            print()
        return self.data
    def close(self): self._ears.stop()
def test():
    pin = Pin(23 if platform == "esp32" else 16, Pin.IN)
    print("Waiting for IR data...")
    irg = IR_GET(pin)
    return irg.acquire()
)py", nullptr},
    {"ir_rx.test", kMicro, R"py(
import time
from machine import Pin
from sys import platform
from ir_rx.print_error import print_error
from ir_rx.nec import NEC_8, NEC_16, SAMSUNG
from ir_rx.sony import SONY_12, SONY_15, SONY_20
from ir_rx.philips import RC5_IR, RC6_M0
def cb(data, addr, ctrl):
    if data < 0: print("Repeat code.")
    else: print("Data 0x{:02x} Addr 0x{:04x} Ctrl 0x{:02x}".format(data, addr, ctrl))
def test(proto=0):
    pin = Pin(23 if platform == "esp32" else 16, Pin.IN)
    kinds = (NEC_8, NEC_16, SONY_12, SONY_15, SONY_20, RC5_IR, RC6_M0, None, SAMSUNG)
    if proto == 7: raise NotImplementedError("the remote controls of media centres (MCE) are not there")
    ir = kinds[proto](pin, cb)
    ir.error_function(print_error)
    try:
        while True:
            print("running")
            time.sleep(5)
    except KeyboardInterrupt: ir.close()
)py", nullptr},
    // ---- MicroPython: ir_tx
    {"ir_tx", kMicro, R"py(
import _ir, time
class IR:
    _active_high = True
    _space = 0
    timeit = False
    _tongue, valid = 0, (0xff, 0xff, 0)
    @classmethod
    def active_low(cls): raise ValueError("Cannot set active low on this platform")
    def __init__(self, pin, cfreq, asize=68, duty=33, verbose=False):
        self._pin, self._freq, self._duty, self.verbose, self._until, self._arr = pin, cfreq, duty, verbose, 0, []
    def busy(self): return time.ticks_diff(self._until, time.ticks_us()) > 0
    def _go(self, us):
        while self.busy(): time.sleep_us(200)
        s = _ir.send(self._pin, self._freq / 1000, self._duty, us, -1, False)  # (it goes on while the program does something else)
        self._until = time.ticks_add(time.ticks_us(), int(s * 1000000))
    def transmit(self, addr, data, toggle=0, validate=False):
        if validate:
            if addr > self.valid[0] or addr < 0: raise ValueError("Address out of range", addr)
            if data > self.valid[1] or data < 0: raise ValueError("Data out of range", data)
            if toggle > self.valid[2] or toggle < 0: raise ValueError("Toggle out of range", toggle)
        self._go(self.tx(addr, data, toggle))
    def tx(self, addr, data, toggle): return _ir.flashes(self._tongue, addr, data, 0, 0, 8 if toggle else 0)
class Player(IR):
    def __init__(self, pin, freq=38000, verbose=False, asize=68): super().__init__(pin, freq, asize, 33, verbose)
    def play(self, lst): self._go([x for x in lst])
)py", nullptr},
    {"ir_tx.nec", kMicro, R"py(
import _ir
from ir_tx import IR
class NEC(IR):
    valid, samsung = (0xffff, 0xff, 0), False
    def __init__(self, pin, freq=38000, verbose=False): super().__init__(pin, freq, 68, 33, verbose)
    def tx(self, addr, data, _):
        if addr < 256: addr |= (addr if self.samsung else addr ^ 0xff) << 8
        us = _ir.bits(8, addr | data << 16 | (data ^ 0xff) << 24, 32, False, True)
        if self.samsung: us[0] = us[1] = 4500
        return us
    def repeat(self): self._go([9000, 2250, 563])
)py", nullptr},
    {"ir_tx.sony", kMicro, R"py(
import _ir
from ir_tx import IR
class SONY_ABC(IR):
    bits = 12
    def __init__(self, pin, freq=40000, verbose=False): super().__init__(pin, freq, 42, 30, verbose)
    def tx(self, addr, data, ext):
        v = data & 0x7f | addr << 7
        if self.bits == 20: v = data & 0x7f | (addr & 0x1f) << 7 | ext << 12
        return _ir.bits(24, v, self.bits, False, True)
class SONY_12(SONY_ABC): valid, bits = (0x1f, 0x7f, 0), 12
class SONY_15(SONY_ABC): valid, bits = (0xff, 0x7f, 0), 15
class SONY_20(SONY_ABC): valid, bits = (0x1f, 0x7f, 0xff), 20
)py", nullptr},
    {"ir_tx.philips", kMicro, R"py(
from ir_tx import IR
class RC5(IR):
    _tongue, valid = 17, (0x1f, 0x7f, 1)
    def __init__(self, pin, freq=36000, verbose=False): super().__init__(pin, freq, 28, 30, verbose)
class RC6_M0(IR):
    _tongue, valid = 18, (0xff, 0xff, 1)
    def __init__(self, pin, freq=36000, verbose=False): super().__init__(pin, freq, 44, 30, verbose)
)py", nullptr},
    // ---- Raspberry Pi: what its system does with a receiver and an LED (the drivers gpio-ir and gpio-ir-tx), the commands for that, and evdev
    {"_ircore", kPi, R"py(
import _ir, time, json
from _threading import Event, Thread
from evdev.ecodes import ecodes as _CODES
# A language: how _ir calls it, how long the system waits for the next message before a key counts as let go (ms)
KINDS = {"nec": ((8, 9, 10, 3, 20), 110), "sony": ((24,), 100), "rc-5": ((17,), 114), "rc-6": ((18,), 114), "jvc": ((5,), 125), "sharp": ((23,), 125)}
OTHER = {"rc5": "rc-5", "rc6": "rc-6", "sirc": "sony"}
SILENCE = 0.125  # s: a message is over when the next one begins, or after that time
# Which languages the system knows (at first that of a media centre's remote control, rc-6), and its table of keys. With the lab's
# Linux every program of the computer has the same ones, as on a real system, where they are in the kernel: the system keeps them.
_mine = [("rc-6",), {}, None, None]  # (and for a system: the text of its table, and what that text means)
def _kept(name, value=None):  # None: there is no system, or it keeps nothing of this name
    try:
        import _linux
        if value is None: return _linux.note(name)
        _linux.note(name, value)
    except (ImportError, OSError): return None
def languages():
    s = _kept("ir:on")
    return _mine[0] if s is None else tuple(s.split())
def keys():
    s = _kept("ir:table")
    if s is None: return _mine[1]
    if s != _mine[2]: _mine[2], _mine[3] = s, dict([(int(k), v) for k, v in json.loads(s).items()])
    return _mine[3]
def keep_languages(names):
    _mine[0] = tuple(names)
    _kept("ir:on", " ".join(names) + " ")
def keep_keys(t):
    _mine[1] = dict(t)
    _kept("ir:table", json.dumps(dict([(str(k), v) for k, v in t.items()])))
def overlays():  # what the system was told of: the lines of config.txt, and what dtoverlay has added since it started
    all = []
    for name in ("config.txt", "/boot/firmware/config.txt"):
        try:
            with open(name) as f: lines = f.read().splitlines()
        except OSError: lines = []
        for s in lines:
            s = s.split("#")[0].strip()
            if s[:10] == "dtoverlay=": all.append(s[10:].split(","))
    for s in (_kept("overlays") or "").splitlines():
        if s.strip(): all.append(s.replace(",", " ").split())
    return all
def wired():  # (the pin of its receiver, the pin of its LED); None: it has none
    ears = led = None
    for w in overlays():
        pin = int(dict([x.split("=", 1) for x in w[1:] if "=" in x]).get("gpio_pin", 18))
        if w[0] == "gpio-ir-tx": led = pin
        elif w[0] == "gpio-ir" and ears is None: ears = pin
    return ears, led
class Core:
    ears = led = None
    def __init__(self):
        self.devices, self.coming, self.last, self.down, self.there, self.raw = [], [], [0, 0, 0, 0, 0, 0], None, Event(), []
        for w in overlays(): self.overlay(w)
    def overlay(self, w):  # gpio-ir, gpio_pin=17
        set_ = dict([x.split("=", 1) for x in w[1:] if "=" in x])
        pin = int(set_.get("gpio_pin", 18))
        if w[0] == "gpio-ir-tx": self.led = pin
        elif w[0] == "gpio-ir" and self.ears is None:
            self.ears = _ir.hearing(pin, -1, 512, 200, 50, 0)
            self.ears.tell(self.came)
            self.ears.begin()
            Thread(target=self.work, daemon=True).start()
    def came(self):
        got = self.ears.read()
        self.ears.resume()
        if got:
            self.coming.append((time.monotonic() - 0.01, got[0]))
            self.there.set()
    def say(self, *all):  # an event for everybody who listens, and the mark that ends it
        now = time.time()
        for d in self.devices: d._hear([(now,) + e for e in all] + [(now, 0, 0, 0)])
    def up(self):
        if self.down: self.say((1, self.down[0], 0))
        self.down = None
    def report(self, t):
        mask = sum([1 << k for n in languages() for k in KINDS[n][0]])
        known, kind, a, c, extra, bits, flags, raw = _ir.understand(t, *self.last, mask)
        for f in self.raw: f(t, None)
        if not known: return
        self.last[:] = [kind, a, c, extra, bits, flags]
        if flags & 1 and not raw:  # "the key is still down"
            if self.code is None: return
            self.say((4, 4, self.code))
            for f in self.raw: f(None, (self.name, self.code, True, 0))
        else:
            name, code = meant(kind, a, c, bits, raw)
            toggle, key = flags >> 3 & 1, keys().get(code)
            self.ears.nameless(None if key else "0x%02x" % code)
            new = not self.down or self.down[1:4] != (name, code, toggle)
            if new: self.up()
            self.say((4, 4, code), *([(1, key, 1)] if new and key else []))
            for f in self.raw: f(None, (name, code, False, toggle))
            if new and key: self.down, self.again = (key, name, code, toggle), time.monotonic() + 0.5
            self.code, self.name = code, name
        every = [p for k, p in KINDS.values() if kind in k][0]
        self.until = time.monotonic() + SILENCE + every / 1000
    code = name = None
    def work(self):
        while True:
            now = time.monotonic()
            while self.coming and (len(self.coming) > 1 or now > self.coming[0][0] + SILENCE - 1e-4): self.report(self.coming.pop(0)[1])
            if self.down and now > self.until - 1e-4: self.up()
            if self.down and now > self.again - 1e-4:
                self.say((1, self.down[0], 2))
                self.again += 0.125
            due = [x[0] + SILENCE for x in self.coming[:1]] + ([self.until, self.again] if self.down else [])
            self.there.wait(max(0, min(due) - now) if due else None)
            self.there.clear()
_it = None
def core():
    global _it
    if _it is None: _it = Core()
    return _it
def meant(kind, a, c, bits, raw):  # the language, and the number by which the system calls a key
    b = [raw >> k & 255 for k in (0, 8, 16, 24)]
    if kind in KINDS["nec"][0]:
        if b[2] ^ b[3] != 255: return "nec32", b[1] << 24 | b[0] << 16 | b[3] << 8 | b[2]
        return ("necx", b[0] << 16 | b[1] << 8 | b[2]) if b[0] ^ b[1] != 255 else ("nec", b[0] << 8 | b[2])
    if kind == 24: return "sony%d" % bits, (a & 31) << 16 | (a >> 5 & 255) << 8 | c if bits == 20 else a << 16 | c
    return {17: "rc5", 18: "rc6_0", 5: "jvc", 23: "sharp"}[kind], a << 8 | c
def lengths(name, x):  # the other way round: kHz, us of light, darkness ...
    a, b, c, d = x >> 24 & 255, x >> 16 & 255, x >> 8 & 255, x & 255
    if name == "nec": return 38, _ir.flashes(8, c, d, 0, 0, 0)
    if name == "necx": return 38, _ir.bits(8, b | c << 8 | d << 16 | (d ^ 255) << 24, 32, False, True)
    if name == "nec32": return 38, _ir.bits(8, b | a << 8 | d << 16 | c << 24, 32, False, True)
    if name in ("sony12", "sony15"): return 40, _ir.flashes(24, b, d & 127, 0, int(name[4:]), 0)
    if name == "sony20": return 40, _ir.flashes(24, b & 31 | c << 5, d & 127, 0, 20, 0)
    if name == "rc5": return 36, _ir.flashes(17, c & 31, d & 127, 0, 0, 0)
    if name == "rc6_0": return 36, _ir.flashes(18, c, d, 0, 0, 0)
    if name == "jvc": return 38, _ir.flashes(5, c, d, 0, 0, 0)
    if name == "sharp": return 38, _ir.flashes(23, c, d, 0, 0, 0)
    raise ValueError(name)
def keymap(text):  # a table of keys: (languages, {number: key}); the two ways in which ir-keytable's files are written
    names, table = [], {}
    for s in text.splitlines():
        if s[:1] == "#":
            if "type:" in s: names += [w.strip().lower() for w in s.split("type:")[1].split(",")]
            continue
        w = s.replace("=", " ").replace('"', " ").replace(":", " ").split()
        if len(w) < 2: continue
        if w[0] == "protocol": names.append(w[1].lower())
        elif w[0][:2].lower() == "0x": table[int(w[0], 16)] = _CODES.get(w[1], 0) or _CODES.get("KEY_" + w[1], 0)
    return names, table
def family(name):
    name = OTHER.get(name.lower(), name.lower())
    return [k for k in KINDS] if name == "all" else [k for k in KINDS if name.replace("_", "-")[:len(k)] == k or name[:len(k)] == k]
def _tested(t, e):  # ir-keytable -t
    if e is None: return
    name, code, again, toggle = e
    at = "%.6f: " % time.time()
    print("%slirc protocol(%s): scancode = 0x%x%s%s" % (at, name, code, " repeat" if again else "", " toggle=1" if toggle else ""))
    print("%sevent type EV_MSC(0x04): scancode = 0x%02x" % (at, code))
class _Printed:  # a listener that prints the keys
    def _hear(self, all):
        for at, kind, code, value in all:
            if kind == 1:
                from evdev.ecodes import KEY
                name = KEY.get(code, "?")
                print("%.6f: event type EV_KEY(0x01) key_%s: %s(0x%04x)" % (at, ("up", "down", "repeat")[value], name if isinstance(name, str) else name[-1], code))
            elif kind == 0: print("%.6f: event type EV_SYN(0x00)." % at)
def keytable(w):  # ir-keytable ...
    s, k, shows = "", 0, True
    if wired()[0] is None: return None, "/sys/class/rc/: No such file or directory\nNo devices found\n", 1
    def value():
        nonlocal k
        k += 1
        return w[k]
    while k < len(w):
        x, more = (w[k].split("=", 1) + [None])[:2] if w[k][:2] == "--" else (w[k][:2], w[k][2:] or None)
        shows = shows and x in ("-v", "-s", "--sysdev", "--verbose")
        if x in ("-p", "--protocol"):
            names = (more or value()).replace(" ", "").split(",")
            bad = [n for n in names if not family(n) and n != "lirc"]
            if bad: return s, "Protocol %s invalid\n" % bad[0], 1
            keep_languages([f for n in names for f in family(n)])
            s += "Protocols changed to %s \n" % " ".join(languages())
        elif x in ("-c", "--clear"):
            keep_keys({})
            s += "Old keytable cleared\n"
        elif x in ("-w", "--write"):
            name = more or value()
            try:
                with open(name) as f: names, table = keymap(f.read())
            except OSError: return s, "Failed to read table file %s\n" % name, 1
            t = dict(keys())
            t.update(table)
            keep_keys(t)
            s += "Read %s table\nWrote %d keycode(s) to driver\n" % (name, len(table))
            on = [f for n in names for f in family(n)]
            if on:
                keep_languages(on)
                s += "Protocols changed to %s \n" % " ".join(on)
        elif x in ("-k", "--set-key"):
            t = dict(keys())
            for p in (more or value()).split(","):
                code, key = p.split("=" if "=" in p else ":")
                t[int(code, 0)] = _CODES.get(key, 0)
            keep_keys(t)
            s += "Wrote %d keycode(s) to driver\n" % len((w[k] if not more else more).split(","))
        elif x in ("-r", "--read"): s += "".join(["scancode 0x%04x = %s\n" % (a, _name(b)) for a, b in sorted(keys().items())])
        elif x in ("-t", "--test"):
            print(s + "Testing events. Please, press CTRL-C to abort.")
            c, me = core(), _Printed()
            c.raw.append(_tested)
            c.devices.append(me)
            try:
                while True: time.sleep(1)
            finally:
                c.raw.remove(_tested)
                c.devices.remove(me)
        elif x in ("-s", "--sysdev", "-D", "--delay", "-P", "--period", "-a", "--auto-load"): more or value()
        elif x not in ("-v", "--verbose"): return s, "ir-keytable: this simulated computer does not know %s\n" % w[k], 1
        k += 1
    if shows:
        s += "Found /sys/class/rc/rc0/ with:\n\tName: gpio_ir_recv\n\tDriver: gpio_ir_recv\n\tDefault keymap: rc-rc6-mce\n\tInput device: /dev/input/event0\n\tLIRC device: /dev/lirc0\n"
        s += "\tSupported kernel protocols: lirc %s\n\tEnabled kernel protocols: lirc %s\n\tbus: 25, vendor/product: 0001:0001, version: 0x0100\n\tRepeat delay: 500 ms, repeat period: 125 ms\n" % (" ".join(KINDS), " ".join(languages()))
    return s, "", 0
def _name(code):
    from evdev.ecodes import KEY
    n = KEY.get(code, "KEY_RESERVED")
    return n if isinstance(n, str) else n[-1]
def control(w):  # ir-ctl ...
    k, khz, gap, once, hears, many = 0, None, 0.125, False, False, []
    ears, led = wired()
    def value():
        nonlocal k
        k += 1
        return w[k]
    while k < len(w):
        x, more = (w[k].split("=", 1) + [None])[:2] if w[k][:2] == "--" else (w[k][:2], w[k][2:] or None)
        if x in ("-S", "--scancode"):
            name, _, code = (more or value()).partition(":")
            try: many.append(lengths(name.lower().replace("-", "_") if name[:3].lower() == "rc6" else name.lower(), int(code, 0)))
            except ValueError: return None, "error: invalid scancode argument '%s:%s'\n" % (name, code), 1
        elif x in ("-s", "--send"):
            with open(more or value()) as f: t = f.read().split()
            if "+" in "".join(t): us = [abs(int(n)) for n in t]  # +9000 -4500 +560 ...
            else:
                us = [int(n) for n in t if n.isdigit()]
                if "carrier" in t: khz, us = us.pop(0) / 1000, us
            many.append((38, us))
        elif x in ("-c", "--carrier"): khz = int(more or value()) / 1000
        elif x in ("-g", "--gap"): gap = int(more or value()) / 1000000
        elif x in ("-1", "--one-shot"): once = True
        elif x in ("-r", "--receive"): hears = True
        elif x in ("-d", "--device", "-D", "--duty-cycle", "-e", "--emitters", "-t", "--timeout"): more or value()
        elif x not in ("--mode2", "-v", "--verbose", "-m", "-n"): return None, "ir-ctl: this simulated computer does not know %s\n" % w[k], 1
        k += 1
    if many:
        if led is None: return None, "/dev/lirc0: cannot open: No such file or directory\n" if ears is None else "/dev/lirc0: device cannot send\n", 1
        for n, (own, us) in enumerate(many):
            if n: time.sleep(gap)
            _ir.send(led, khz or own, 33, us, -1, True)
    if hears:
        if ears is None: return None, "/dev/lirc0: cannot open: No such file or directory\n", 1
        c, got, there = core(), [], Event()
        def hear(t, e):
            if t is not None:
                got.append(t)
                there.set()
        c.raw.append(hear)
        try:
            while True:
                there.wait()
                there.clear()
                while got:
                    t = got.pop(0)
                    if "--mode2" in w: print("\n".join(["%s %d" % ("space" if n & 1 else "pulse", x * 50) for n, x in enumerate(t[1:])] + ["timeout 125000"]))
                    else: print(" ".join([("-%d" if n & 1 else "+%d") % (x * 50) for n, x in enumerate(t[1:])]) + " # timeout 125000")
                    if once: return "", "", 0
        finally: c.raw.remove(hear)
    return "", "", 0
def command(name, w):  # what it writes, what it writes of a mistake, its number
    s, wrong, code = keytable(w) if name == "ir-keytable" else control(w)
    return s or "", wrong, code
)py", nullptr},
    {"evdev.ecodes", kPi, R"py(
# The numbers of Linux for what its input devices tell
EV_SYN, EV_KEY, EV_REL, EV_ABS, EV_MSC, EV_LED, EV_REP = 0, 1, 2, 3, 4, 17, 20
SYN_REPORT, MSC_SCAN = 0, 4
ecodes = {}
_first = ("RESERVED ESC 1 2 3 4 5 6 7 8 9 0 MINUS EQUAL BACKSPACE TAB Q W E R T Y U I O P LEFTBRACE RIGHTBRACE ENTER LEFTCTRL A S D F G H J K L SEMICOLON APOSTROPHE GRAVE LEFTSHIFT BACKSLASH Z X C V B N M "
          "COMMA DOT SLASH RIGHTSHIFT KPASTERISK LEFTALT SPACE CAPSLOCK F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 NUMLOCK SCROLLLOCK KP7 KP8 KP9 KPMINUS KP4 KP5 KP6 KPPLUS KP1 KP2 KP3 KP0 KPDOT").split()
_more = ("F11 87 F12 88 KPENTER 96 RIGHTCTRL 97 KPSLASH 98 RIGHTALT 100 HOME 102 UP 103 PAGEUP 104 LEFT 105 RIGHT 106 END 107 DOWN 108 PAGEDOWN 109 INSERT 110 DELETE 111 MUTE 113 VOLUMEDOWN 114 VOLUMEUP 115 POWER 116 "
         "KPEQUAL 117 PAUSE 119 STOP 128 MENU 139 SETUP 141 SLEEP 142 WAKEUP 143 BACK 158 FORWARD 159 EJECTCD 161 NEXTSONG 163 PLAYPAUSE 164 PREVIOUSSONG 165 STOPCD 166 RECORD 167 REWIND 168 HOMEPAGE 172 "
         "EXIT 174 PLAYCD 200 PLAY 207 FASTFORWARD 208 SEARCH 217 MEDIA 226 OK 352 SELECT 353 GOTO 354 CLEAR 355 POWER2 356 OPTION 357 INFO 358 TIME 359 VENDOR 360 ARCHIVE 361 PROGRAM 362 CHANNEL 363 "
         "FAVORITES 364 EPG 365 PVR 366 LANGUAGE 368 TITLE 369 SUBTITLE 370 ANGLE 371 ZOOM 372 MODE 373 SCREEN 375 PC 376 TV 377 TV2 378 VCR 379 SAT 381 CD 383 TAPE 384 RADIO 385 TUNER 386 PLAYER 387 "
         "TEXT 388 DVD 389 AUX 390 MP3 391 AUDIO 392 VIDEO 393 LIST 395 RED 398 GREEN 399 YELLOW 400 BLUE 401 CHANNELUP 402 CHANNELDOWN 403 FIRST 404 LAST 405 AB 406 NEXT 407 RESTART 408 SLOW 409 SHUFFLE 410 "
         "BREAK 411 PREVIOUS 412 DIGITS 413 NUMERIC_0 512 NUMERIC_1 513 NUMERIC_2 514 NUMERIC_3 515 NUMERIC_4 516 NUMERIC_5 517 NUMERIC_6 518 NUMERIC_7 519 NUMERIC_8 520 NUMERIC_9 521 NUMERIC_STAR 522 NUMERIC_POUND 523").split()
KEY = {}
for _k, _n in enumerate(_first): KEY[_k] = "KEY_" + _n
for _k in range(0, len(_more), 2): KEY[int(_more[_k + 1])] = "KEY_" + _more[_k]
for _k, _n in KEY.items(): ecodes[_n] = _k
KEY[113] = ["KEY_MIN_INTERESTING", "KEY_MUTE"]  # (two names for one number: that is how it is)
ecodes["KEY_MIN_INTERESTING"] = 113
for _n, _k in (("EV_SYN", 0), ("EV_KEY", 1), ("EV_REL", 2), ("EV_ABS", 3), ("EV_MSC", 4), ("EV_LED", 17), ("EV_REP", 20), ("SYN_REPORT", 0), ("MSC_SCAN", 4)): ecodes[_n] = _k
globals().update(ecodes)
EV = {0: "EV_SYN", 1: "EV_KEY", 2: "EV_REL", 3: "EV_ABS", 4: "EV_MSC", 17: "EV_LED", 20: "EV_REP"}
SYN, MSC, REP, keys = {0: "SYN_REPORT"}, {4: "MSC_SCAN"}, {0: "REP_DELAY", 1: "REP_PERIOD"}, KEY
bytype = {0: SYN, 1: KEY, 4: MSC, 20: REP}
)py", nullptr},
    {"evdev", kPi, R"py(
import _ircore, time
from _threading import Event
from evdev import ecodes
class EvdevError(Exception): pass
class InputEvent:
    def __init__(self, sec, usec, type, code, value): self.sec, self.usec, self.type, self.code, self.value = sec, usec, type, code, value
    def timestamp(self): return self.sec + self.usec / 1000000
    def __str__(self): return "event at %f, code %02d, type %02d, val %02d" % (self.timestamp(), self.code, self.type, self.value)
    def __repr__(self): return "InputEvent(%r, %r, %r, %r, %r)" % (self.sec, self.usec, self.type, self.code, self.value)
class KeyEvent:
    key_up, key_down, key_hold = 0, 1, 2
    def __init__(self, event, allow_unknown=False):
        self.event, self.keystate, self.scancode = event, event.value, event.code
        if event.code not in ecodes.KEY and not allow_unknown: raise KeyError(event.code)
        self.keycode = ecodes.KEY.get(event.code, "0x%02X" % event.code)
    def __str__(self): return "key event at %f, %s (%s), %s" % (self.event.timestamp(), self.scancode, self.keycode, ("up", "down", "hold")[self.keystate])
class SynEvent:
    def __init__(self, event): self.event = event
    def __str__(self): return "synchronization event at %f, SYN_REPORT" % self.event.timestamp()
def categorize(event): return KeyEvent(event) if event.type == 1 else SynEvent(event) if event.type == 0 else event
def list_devices(input_device_dir="/dev/input"): return ["/dev/input/event0"] if _ircore.core().ears else []
def is_device(fn): return fn in list_devices()
class _Loop:  # async for event in ...
    def __init__(self, of): self._of = of
    def __aiter__(self): return self
    async def __anext__(self): return await self._of.async_read_one()
class DeviceInfo:
    def __init__(self): self.bustype, self.vendor, self.product, self.version = 25, 1, 1, 256
    def __str__(self): return "bus: 0019, vendor 0001, product 0001, version 0100"
class InputDevice:
    def __init__(self, dev):
        self.path = str(dev)
        if self.path not in list_devices(): raise FileNotFoundError(2, "No such file or directory", self.path)
        self.name, self.phys, self.uniq, self.version, self.info, self.fd = "gpio_ir_recv", "gpio_ir_recv/input0", "", 65537, DeviceInfo(), 3
        self._q, self._there = [], Event()
        _ircore.core().devices.append(self)
    def _hear(self, all):
        for at, kind, code, value in all: self._q.append(InputEvent(int(at), int(at % 1 * 1000000), kind, code, value))
        self._there.set()
    @property
    def in_waiting(self): return len(self._q)
    def fileno(self): return self.fd
    def read_one(self): return self._q.pop(0) if self._q else None
    def read(self):
        if not self._q: raise BlockingIOError(11, "Resource temporarily unavailable")
        all, self._q = self._q, []
        return iter(all)
    def read_loop(self):
        while True:
            while self._q: yield self._q.pop(0)
            self._there.wait()
            self._there.clear()
    async def async_read_one(self):
        import asyncio
        while not self._q: await asyncio.sleep(0.005)
        return self._q.pop(0)
    async def async_read(self):
        e = [await self.async_read_one()]
        return iter(e + [self._q.pop(0) for _ in range(len(self._q))])
    def async_read_loop(self): return _Loop(self)
    def capabilities(self, verbose=False, absinfo=True):
        keys = sorted([k for k in set(_ircore.keys().values()) if k])
        if not verbose: return {0: [0, 1, 4], 1: keys, 4: [4]}
        return {("EV_SYN", 0): [("SYN_REPORT", 0)], ("EV_KEY", 1): [(ecodes.KEY[k], k) for k in keys], ("EV_MSC", 4): [("MSC_SCAN", 4)]}
    def active_keys(self, verbose=False):
        d = _ircore.core().down
        return [] if not d else [(ecodes.KEY[d[0]], d[0])] if verbose else [d[0]]
    def leds(self, verbose=False): return []
    def grab(self): pass
    def ungrab(self): pass
    def close(self):
        if self in _ircore.core().devices: _ircore.core().devices.remove(self)
    def __enter__(self): return self
    def __exit__(self, *all): self.close()
    def __str__(self): return 'device %s, name "%s", phys "%s", uniq ""' % (self.path, self.name, self.phys)
    def __repr__(self): return "InputDevice(%r)" % self.path
    def __eq__(self, o): return isinstance(o, InputDevice) and self.path == o.path
    def __hash__(self): return hash(self.path)
)py", nullptr},
    {"evdev.util", kPi, "from evdev import list_devices, is_device, categorize\n", nullptr},
    {"evdev.events", kPi, "from evdev import InputEvent, KeyEvent, SynEvent\n", nullptr},
    {"evdev.device", kPi, "from evdev import InputDevice, DeviceInfo, EvdevError\n", nullptr},
};

}  // namespace

const std::vector<Book>& remoteBooks() { return kBooks; }

}  // namespace ckt
