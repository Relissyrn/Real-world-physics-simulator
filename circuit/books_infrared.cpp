// =============================================================================
//  circuit/books_infrared.cpp  -  remote controls: the libraries
// =============================================================================
//  For sketches: IRremote.h (and .hpp) with what its versions 2 to 5 have. The smaller ones,
//  those of an ESP32, for MicroPython and for a Raspberry Pi are in books_remotes.cpp.
//
//  What the flashes mean, and how long they have to be, is in infrared.cpp; _ir measures
//  them and makes them. Here is only what each of the libraries calls it.
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

constexpr int           kHere = Book::Sketch;
const std::vector<Book> kBooks = {
    // ---- Arduino: IRremote
    {"_infra", kHere, R"py(
import _ir, time
from _sketch import UNO, BOARD
LIGHT = 13 if UNO else 2 if BOARD == "ESP32" else 25
WAIT = 4e-6 if UNO else 1e-6  # how long it takes to see that nothing has come
# Where it sends; which languages it knows (a bit for each); how many lengths it has room for; how many ticks of darkness end a message;
# by how many us the receiver makes the flashes longer; for how many % of each period the LED is on
setup = [3 if UNO else 4 if BOARD == "ESP32" else 16, -1, 200 if UNO else 750, 160, 20, 30]
feed = [-1, -1]  # the lights that show what comes and what goes
ears = []
UNKNOWN, WIDTH, DISTANCE, DENON, JVC, LG, LG2, NEC, NEC2, ONKYO, APPLE = 0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 3
PANASONIC, KASEIKYO, RC5, RC6, RC6A, SAMSUNG, SAMSUNGLG, SAMSUNG48, SHARP, SONY = 11, 12, 17, 18, 19, 20, 21, 22, 23, 24
AGAIN, BYSELF, WRONG, TOGGLE, EXTRA, OTHER, FULL, HIGH = 1, 2, 4, 8, 16, 32, 64, 128
def _irSetup(*all):
    setup[:] = all
    return 1
def setLEDFeedback(pin, on=3):
    if isinstance(pin, bool): pin, on = 0, 3 if pin else 0
    feed[:] = [(pin or LIGHT) if on & 1 else -1, (pin or LIGHT) if on & 2 else -1]
    for e in ears: e.led(feed[0])
def enableLEDFeedback(): setLEDFeedback(True)
def disableLEDFeedback(): setLEDFeedback(False)
setFeedbackLED = setLEDFeedback
def getProtocolString(t): return _ir.name(t)
def bitreverse32Bit(x): return _ir.turned(x, 32)
def printActiveIRProtocols(to):
    for bit, name in ((NEC, "NEC/NEC2/Onkyo/Apple, "), (PANASONIC, "Panasonic/Kaseikyo, "), (DENON, "Denon/Sharp, "), (SONY, "Sony, "), (RC5, "RC5, "), (RC6, "RC6, "), (LG, "LG, "),
                      (JVC, "JVC, "), (SAMSUNG, "Samsung, "), (DISTANCE, "Universal Pulse Distance Width, "), (UNKNOWN, "Hash ")):
        if setup[1] >> bit & 1: to.print(name)
class Data:  # IRData
    def __init__(self, params=None):
        self.protocol = self.address = self.command = self.extra = self.numberOfBits = self.flags = self.decodedRawData = self.rawlen = self.initialGapTicks = 0
        self.rawDataPtr = params
class Params:  # what has come, in ticks of 50 us
    def __init__(self):
        self.StateForISR, self.IRReceivePin, self.OverflowFlag, self.rawlen, self.initialGapTicks, self.rawbuf = 0, 0, False, 0, 0, [0]
irparams = Params()
def printIRResultShort(to, d, gap=True):
    if d.flags & FULL: return to.println("Overflow")
    s = "Protocol=" + _ir.name(d.protocol)
    if d.protocol == UNKNOWN:
        if setup[1] & 1: s += " Hash=0x%X" % d.decodedRawData
        return to.println(s + " %d bits (incl. gap and start) received" % ((irparams.rawlen + 1) // 2))
    if d.protocol != WIDTH and d.protocol != DISTANCE: s += " Address=0x%X Command=0x%X" % (d.address, d.command)
    if d.flags & EXTRA: s += " Extra=0x%X" % d.extra
    if d.flags & WRONG: s += " Parity fail"
    if d.flags & TOGGLE: s += " Toggle=1"
    if d.flags & (AGAIN | BYSELF):
        s += " Auto-Repeat" if d.flags & BYSELF else " Repeat"
        if gap: s += " gap=%dus" % (irparams.initialGapTicks * 50)
    if not d.flags & AGAIN or d.decodedRawData:
        s += " Raw-Data=0x%X %d bits %s first" % (d.decodedRawData, d.numberOfBits, "MSB" if d.flags & HIGH else "LSB")
    to.println(s)
def means(t):  # of a message in no known language: its beginning, a one, a zero
    m, g = t[3:], t[4::2]
    m = m[::2][:len(g)]
    by = g if max(g) * 5 > min(g) * 7 else m
    middle = (min(by) + max(by)) / 2
    def mean(v): return int(sum(v) / max(1, len(v)) + 0.5) * 50
    one, zero = [k for k, x in enumerate(by) if x > middle], [k for k, x in enumerate(by) if x <= middle]
    return t[1] * 50, t[2] * 50, mean([m[k] for k in one]), mean([g[k] for k in one]), mean([m[k] for k in zero]), mean([g[k] for k in zero])
class IRrecv:
    def __init__(self, pin=-1, led=None):
        self.pin, self.ears, self.passed, self.fn = pin, None, 0, None
        self.irparams = irparams
        self.decodedIRData = Data(irparams)
        self.lastDecodedProtocol = self.lastDecodedAddress = self.lastDecodedCommand = self.repeatCount = 0
        if led is not None: setLEDFeedback(led, 0)
    def setReceivePin(self, pin): self.pin = irparams.IRReceivePin = pin
    def begin(self, pin, a=False, b=0):
        on, led = (a, b) if isinstance(a, bool) else (b, a)
        self.setReceivePin(pin)
        if on: setLEDFeedback(led, 3)
        self.start()
    def start(self, us=0, anew=True):
        if self.pin < 0: raise RuntimeError("the receiver has no pin yet: IrReceiver.begin(pin) names it")
        if self.ears is None:
            self.ears = _ir.hearing(self.pin, feed[0], setup[2], setup[3], 50.5 if UNO else 50, 2 if UNO else 1)  # (an Uno's timer counts 101 half microseconds)
            ears.append(self.ears)
            if self.fn: self.ears.tell(self.fn)
        self.ears.begin(anew)
        self.ears.resume()
    def enableIRIn(self): self.start()
    def restartTimer(self, us=0):
        if self.ears: self.ears.begin(False)
        else: self.start()
    def restartAfterSend(self): pass
    def stop(self):
        if self.ears: self.ears.stop()
    stopTimer = disableIRIn = end = stop
    def available(self): return self.ears is not None and self.ears.read() is not None
    def read(self): return self.decodedIRData if self.decode() else None
    def isIdle(self): return self.ears is None or self.ears.idle()
    def resume(self):
        if self.ears: self.ears.resume()
    def registerReceiveCompleteCallback(self, fn):
        self.fn = fn
        if self.ears: self.ears.tell(fn)
    def blink13(self, on): setLEDFeedback(13 if on else 0, 3 if on else 0)
    def decode(self, old=None):
        got = self.ears.read() if self.ears else None
        if got is None:
            time.sleep(WAIT)
            return False
        ticks, full = got
        d, p = self.decodedIRData, irparams
        p.rawbuf, p.rawlen, p.OverflowFlag, p.initialGapTicks = ticks, len(ticks), full, ticks[0]
        d.rawlen, d.initialGapTicks, d.extra = len(ticks), ticks[0], 0
        if full:
            d.protocol, d.address, d.command, d.numberOfBits, d.flags, d.decodedRawData = 0, 0, 0, 0, FULL, 0
        else:
            self.lastDecodedProtocol, self.lastDecodedAddress, self.lastDecodedCommand = d.protocol, d.address, d.command
            known, d.protocol, d.address, d.command, d.extra, d.numberOfBits, d.flags, d.decodedRawData = _ir.understand(ticks, d.protocol, d.address, d.command, d.extra, d.numberOfBits, d.flags, setup[1])
            if not known: d.numberOfBits, d.decodedRawData = (32, d.decodedRawData) if setup[1] & 1 else (0, 0)
            if PANASONIC <= d.protocol < RC5: d.decodedRawData >>= 16  # (who made it is not part of it)
            if UNO: d.decodedRawData &= 0xffffffff
            self.repeatCount = self.repeatCount + 1 if d.flags & (AGAIN | BYSELF) else 0
        if old is not None: self.before(old, d, ticks, full)
        time.sleep(4e-4 if UNO else 3e-5)
        return True
    def before(self, r, d, ticks, full):  # as it was in version 2: the first bit is the highest one, and a repetition is 0xFFFFFFFF
        r.decode_type, r.bits, r.address, r.isRepeat = d.protocol, d.numberOfBits, d.address, d.flags & AGAIN != 0
        r.rawbuf, r.rawlen, r.overflow, r.magnitude = ticks, len(ticks), full, 0
        if d.flags & AGAIN and not d.decodedRawData: r.value, r.bits = 0xffffffff, 0
        else: r.value = (d.decodedRawData if d.flags & HIGH or not d.protocol else _ir.turned(d.decodedRawData, d.numberOfBits)) & 0xffffffff
    # ---- What it prints
    def getProtocolString(self, t=None): return _ir.name(self.decodedIRData.protocol if t is None else t)
    def printActiveIRProtocols(self, to): printActiveIRProtocols(to)
    def printIRResultShort(self, to, gap=True, check=True):
        printIRResultShort(to, self.decodedIRData, gap)
        d = self.decodedIRData
        if check and 0 < d.protocol <= DISTANCE and d.initialGapTicks < 300:
            to.println("\r\nSpace of %d us between two detected transmission is smaller than the minimal gap of 15000 us known for implemented protocols like NEC, Sony, RC5 etc.." % (d.initialGapTicks * 50))
            to.println("But it can be OK for some yet unsupported protocols, and especially for repeats.")
            to.println("If you get unexpected results, try to increase the RECORD_GAP_MICROS in IRremote.h.\r\n")
        return True
    def printIRResultMinimal(self, to):
        d = self.decodedIRData
        if d.protocol: return to.print("P=%d A=0x%X C=0x%X Raw=0x%X%s" % (d.protocol, d.address, d.command, d.decodedRawData, " R" if d.flags & (AGAIN | BYSELF) else ""))
        to.println("P=0%s %d bits received" % (" #=0x%X" % d.decodedRawData if setup[1] & 1 else "", (irparams.rawlen + 1) // 2))
    def printIRResultRawFormatted(self, to, us=True):
        t, unit = irparams.rawbuf, 50 if us else 1
        to.println("rawData[%d]: " % len(t))
        to.println(" -%d" % (t[0] * unit))
        s, n, all = "", 0 if self.decodedIRData.protocol in (DENON, SHARP) else 6, 0
        for k in range(1, len(t)):
            x = t[k] * unit
            all += x
            s += (" +" if k & 1 else "-") + ("%4d" % x if us else "%2d" % x) + ("," if k & 1 and k + 1 < len(t) else "")
            n += 1
            if n & 7 == 0:
                to.println(s)
                s = ""
        if s: to.println(s)
        to.println("Sum: %d" % all)
    def mended(self):  # the receiver makes the flashes a little longer, and the pauses shorter
        return [x * 50 - setup[4] if k % 2 == 0 else x * 50 + setup[4] for k, x in enumerate(irparams.rawbuf[1:])]
    def compensateAndPrintIRResultAsCArray(self, to, us=True):
        v = self.mended() if us else [min(255, (x + 25) // 50) for x in self.mended()]
        to.print(("uint16_t rawData[%d] = {" if us else "uint8_t rawTicks[%d] = {") % len(v))
        to.print("".join([str(x) + ("" if k + 1 == len(v) else ", " if k & 1 else ",") for k, x in enumerate(v)]) + "};  // ")
        printIRResultShort(to, self.decodedIRData)
        to.println("")
    def compensateAndStoreIRResultInArray(self, to):
        for k, x in enumerate(self.mended()): to[k] = min(255, (x + 25) // 50)
    def compensateAndPrintIRResultAsPronto(self, to, khz=38):
        v = self.mended()
        if len(v) & 1: v.append(setup[3] * 50)
        to.print("char prontoData[] = \"0000 %04X 0000 %04X" % (int(4145.146 / khz + 0.5), len(v) // 2))
        to.println("".join([" %04X" % int(x * khz / 1000 + 0.5) for x in v]) + " \";")
    def printIRResultAsCVariables(self, to):
        d = self.decodedIRData
        if d.protocol: to.println("uint16_t address = 0x%X;\r\nuint16_t command = 0x%X;\r\n%s rawData = 0x%X;\r\n" % (d.address, d.command, "uint32_t" if UNO else "uint64_t", d.decodedRawData))
    def printIRSendUsage(self, to):
        d = self.decodedIRData
        if not d.protocol or d.flags & (AGAIN | BYSELF) and not d.flags & OTHER: return False
        if d.protocol == WIDTH or d.protocol == DISTANCE:
            to.println("Send on a %d bit platform with: IrSender.sendPulseDistanceWidth(38, %d, %d, %d, %d, %d, %d, 0x%X, %d, PROTOCOL_IS_LSB_FIRST, <RepeatPeriodMillis>, <numberOfRepeats>);"
                       % ((8 if UNO else 32,) + means(irparams.rawbuf) + (d.decodedRawData, d.numberOfBits)))
        else:
            to.println("Send with: IrSender.send%s(0x%X, 0x%X, %s%s);" % (_ir.name(d.protocol), d.address, d.command, "2, %d" % d.numberOfBits if d.protocol == SONY else "<numberOfRepeats>", ", 0x%X" % d.extra if d.flags & EXTRA else ""))
        return True
IrReceiver = IRrecv()
)py"
     R"py(
class IRsend:
    def __init__(self, pin=-1):
        self.pin, self.khz, self.toggle = pin, 38, 1
    def setSendPin(self, pin): self.pin = pin
    def begin(self, *all):  # (pin, with a light?, which one) or without the pin
        all = list(all)
        if all and not isinstance(all[0], bool): self.pin = all.pop(0)
        on = all.pop(0) if all else True
        feed[1] = (all[0] if all and all[0] else LIGHT) if on else -1
    def enableIROut(self, khz): self.khz = khz / 1000 if khz > 1000 else khz
    def IRLedOff(self): pass
    def ledOff(self): pass
    def go(self, khz, us):
        if UNO and khz: khz = 1000 / int(1000 / khz + 0.5)  # (it waits for whole microseconds)
        _ir.send(setup[0] if self.pin < 0 else self.pin, khz, setup[5], us, feed[1], True)
    def mark(self, us): self.go(self.khz, [us])
    def space(self, us): time.sleep(us * 1e-6)
    def film(self, khz, first, again, every, n):  # n < 0: only what says that the key is still down
        for k in range(max(n, 0) + 1):
            us = first if k == 0 and n >= 0 else again
            self.go(khz, us)
            if k < n: time.sleep(max(0, every * 1000 - sum(us)) * 1e-6)
    def say(self, tongue, address, command, n=0, extra=0, bits=0, flags=0):
        self.film(_ir.khz(tongue), _ir.flashes(tongue, address, command, extra, bits, flags), _ir.flashes(tongue, address, command, extra, bits, flags, True), _ir.period(tongue), n)
    def plain(self, tongue, data, bits, head=True): self.go(_ir.khz(tongue), _ir.bits(tongue, data, bits, True, head))
    def turn(self, auto):  # the bit that tells a new press from a key that is still down
        if not auto: return 0
        self.toggle = 1 - self.toggle
        return TOGGLE if self.toggle else 0
    def write(self, a, b=0, c=None, n=0):
        if c is None:
            n = -1 if a.flags & AGAIN else b
            tongue, address, command, extra, bits = a.protocol, a.address, a.command, a.extra, a.numberOfBits
        else: tongue, address, command, extra, bits = a, b, c, 0, 12
        if tongue <= DISTANCE or tongue > SONY: return 0
        if tongue == RC5 or tongue == RC6: n = max(n, 0)
        self.say(tongue, address, command, n, extra, bits, self.turn(n > 0) if RC5 <= tongue <= RC6A else 0)
        return 1
    # Two numbers: the bits as they are, the highest first, and how many; so it was in version 2
    def sendNEC(self, a, b, n=None):
        if n is not None: self.say(NEC, a, b, n)
        else: self.sendNECMSB(a, b)
    def sendNECMSB(self, data, bits, again=False):
        if again or data & 0xffffffff == 0xffffffff: self.sendNECRepeat()
        else: self.plain(NEC, data, bits)
    def sendNECRaw(self, raw, n=0): self.film(38, _ir.bits(NEC, raw, 32, False), _ir.flashes(NEC, 0, 0, 0, 0, 0, True), 110, n)
    def sendNECRepeat(self): self.say(NEC, 0, 0, -1)
    def sendNEC2(self, a, b, n): self.say(NEC2, a, b, n)
    def sendOnkyo(self, a, b, n): self.say(ONKYO, a, b, n)
    def sendApple(self, a, b, n): self.say(APPLE, a, b, n)
    def sendSamsung(self, a, b, n): self.say(SAMSUNG, a, b, n)
    def sendSamsungLG(self, a, b, n): self.say(SAMSUNGLG, a, b, n)
    def sendSamsung48(self, a, b, n): self.say(SAMSUNG48, a, b, n)
    def sendSAMSUNG(self, data, bits): self.plain(SAMSUNG, data, bits)
    def sendSony(self, a, b, n=None, bits=12):
        if n is None: self.plain(SONY, a, b)
        else: self.say(SONY, a, b, n, 0, bits)
    def sendRC5(self, a, b, n=None, auto=True):
        if n is None: self.plain(RC5, a, b)
        else: self.say(RC5, a, b, n, 0, 0, self.turn(auto))
    def sendRC6(self, a, b, n=None, auto=True):
        if n is None: self.plain(RC6, a, b)
        else: self.say(RC6, a, b, n, 0, 0, self.turn(auto))
    def sendRC6A(self, a, b, n, extra, auto=True): self.say(RC6A, a, b, n, extra, 0, self.turn(auto))
    def sendJVC(self, a, b, n=0):
        if a > 255: self.plain(JVC, a, b, not n)
        else: self.say(JVC, a, b, n)
    def sendLG(self, a, b, n=None):
        if n is None: self.plain(LG, a, b)
        else: self.say(LG, a, b, n)
    def sendLG2(self, a, b, n=0): self.say(LG2, a, b, n)
    def sendPanasonic(self, a, b, n=None):
        if n is None: self.plain(PANASONIC, a << 32 | b, 48)
        else: self.say(PANASONIC, a, b, n, 0x2002)
    def sendKaseikyo(self, a, b, n, who): self.say(KASEIKYO, a, b, n, who)
    def sendKaseikyo_Denon(self, a, b, n): self.say(KASEIKYO, a, b, n, 0x3254)
    def sendKaseikyo_Mitsubishi(self, a, b, n): self.say(KASEIKYO, a, b, n, 0xCB23)
    def sendKaseikyo_Sharp(self, a, b, n): self.say(KASEIKYO, a, b, n, 0x5AAA)
    def sendKaseikyo_JVC(self, a, b, n): self.say(KASEIKYO, a, b, n, 0x0103)
    def sendDenon(self, a, b, n=None, sharp=False):
        if n is None: self.plain(DENON, a, b)
        else: self.say(SHARP if sharp else DENON, a, b, n)
    def sendSharp(self, a, b, n=0): self.say(SHARP, a, b, n)
    def sendRaw(self, buf, n, khz, unit=1): self.go(khz, [(x & 65535) * unit for x in buf[:n]])
    sendRaw_P = sendRaw
    def sendPulseDistanceWidthFromArray(self, khz, hm, hs, om, os, zm, zs, all, bits, high, every, n):
        us, size = [hm, hs] if hm else [], 32 if UNO else 64
        for k in range(bits):
            left = min(size, bits - k // size * size)
            one = all[k // size] >> (left - 1 - k % size if high else k % size) & 1
            us += [om, os] if one else [zm, zs]
        if abs(os - zs) * 4 > os: us.append(om)
        self.film(khz, us, us, every, n)
    def sendPulseDistanceWidth(self, khz, hm, hs, om, os, zm, zs, data, bits, high, every, n):
        self.sendPulseDistanceWidthFromArray(khz, hm, hs, om, os, zm, zs, [data], bits, high, every, n)
    def sendPronto(self, code, n=0):  # "0000 006D 0022 0002 ...": its period, how many pairs come once, and how many again and again
        v = [int(w, 16) for w in str(code).split()]
        if len(v) < 6 or v[0] or not v[1]: return
        us = [int(x * v[1] * 0.241246 + 0.5) for x in v[4:]]
        once, rest = us[:2 * v[2]], us[2 * v[2]:2 * (v[2] + v[3])]
        for k in range(n + 1):
            part = once if k == 0 and once else rest
            if part:
                self.go(4145.146 / v[1], part)
                self.space(part[-1] if len(part) % 2 == 0 else 0)
IrSender = IRsend()
)py",
     nullptr},
    {"IRremote.h", kHere, R"py(
from _infra import IRrecv, IRsend, IrReceiver, IrSender, irparams, _irSetup, setLEDFeedback, setFeedbackLED, enableLEDFeedback, disableLEDFeedback, getProtocolString, bitreverse32Bit, printActiveIRProtocols, printIRResultShort
)py", R"h(
#include <Print.h>
#define VERSION_IRREMOTE "4.4.1"
#define VERSION_IRREMOTE_MAJOR 4
#define VERSION_IRREMOTE_MINOR 4
#define VERSION_IRREMOTE_PATCH 1
#define ENABLE_LED_FEEDBACK true
#define DISABLE_LED_FEEDBACK false
#define USE_DEFAULT_FEEDBACK_LED_PIN 0
#define LED_FEEDBACK_DISABLED 0
#define LED_FEEDBACK_ENABLED_FOR_RECEIVE 1
#define LED_FEEDBACK_ENABLED_FOR_SEND 2
#define MICROS_PER_TICK 50L
#define USECPERTICK 50
#define REPEAT 0xFFFFFFFF
#define RAWBUF 101
#define SIRCS_12_PROTOCOL 12
#define SIRCS_15_PROTOCOL 15
#define SIRCS_20_PROTOCOL 20
#define PROTOCOL_IS_LSB_FIRST false
#define PROTOCOL_IS_MSB_FIRST true
#define SEND_STOP_BIT true
#define NO_REPEATS 0
#define IRDATA_FLAGS_EMPTY 0x00
#define IRDATA_FLAGS_IS_REPEAT 0x01
#define IRDATA_FLAGS_IS_AUTO_REPEAT 0x02
#define IRDATA_FLAGS_PARITY_FAILED 0x04
#define IRDATA_FLAGS_TOGGLE_BIT 0x08
#define IRDATA_TOGGLE_BIT_MASK 0x08
#define IRDATA_FLAGS_EXTRA_INFO 0x10
#define IRDATA_FLAGS_IS_PROTOCOL_WITH_DIFFERENT_REPEAT 0x20
#define IRDATA_FLAGS_WAS_OVERFLOW 0x40
#define IRDATA_FLAGS_IS_MSB_FIRST 0x80
#if !defined(MARK_EXCESS_MICROS)
#define MARK_EXCESS_MICROS 20
#endif
#if !defined(RECORD_GAP_MICROS)
#define RECORD_GAP_MICROS 8000
#endif
#define RECORD_GAP_TICKS (RECORD_GAP_MICROS / 50)
#if !defined(IR_SEND_DUTY_CYCLE_PERCENT)
#define IR_SEND_DUTY_CYCLE_PERCENT 30
#endif
#if defined(__AVR__)
#if !defined(RAW_BUFFER_LENGTH)
#define RAW_BUFFER_LENGTH 200
#endif
typedef uint32_t IRRawDataType;
#else
#if !defined(RAW_BUFFER_LENGTH)
#define RAW_BUFFER_LENGTH 750
#endif
typedef uint64_t IRRawDataType;
#endif
enum decode_type_t { UNKNOWN, PULSE_WIDTH, PULSE_DISTANCE, APPLE, DENON, JVC, LG, LG2, NEC, NEC2, ONKYO, PANASONIC, KASEIKYO, KASEIKYO_DENON, KASEIKYO_SHARP, KASEIKYO_JVC, KASEIKYO_MITSUBISHI, RC5, RC6, RC6A, SAMSUNG, SAMSUNGLG, SAMSUNG48, SHARP, SONY };
class irparams_struct {
public:
  uint8_t StateForISR;
  uint8_t IRReceivePin;
  bool OverflowFlag;
  uint16_t rawlen;
  uint16_t initialGapTicks;
  uint16_t* rawbuf;
};
struct IRData {
  decode_type_t protocol;
  uint16_t address;
  uint16_t command;
  uint16_t extra;
  uint16_t numberOfBits;
  uint8_t flags;
  IRRawDataType decodedRawData;
  uint16_t rawlen;
  uint16_t initialGapTicks;
  irparams_struct* rawDataPtr;
};
struct decode_results {
  decode_type_t decode_type;
  uint16_t address;
  uint32_t value;
  uint8_t bits;
  uint16_t magnitude;
  bool isRepeat;
  uint16_t* rawbuf;
  uint8_t rawlen;
  bool overflow;
};
class IRrecv {
public:
  IRrecv();
  IRrecv(uint8_t pin);
  IRrecv(uint8_t pin, uint8_t led);
  IRData decodedIRData;
  irparams_struct irparams;
  decode_type_t lastDecodedProtocol;
  uint32_t lastDecodedAddress;
  uint32_t lastDecodedCommand;
  uint8_t repeatCount;
  void setReceivePin(uint8_t pin);
  void begin(uint8_t pin, bool feedback = false, uint8_t led = 0);
  void begin(uint8_t pin, uint8_t led, bool feedback);
  void start();
  void start(uint32_t us);
  void enableIRIn();
  void restartTimer();
  void restartTimer(uint32_t us);
  void restartAfterSend();
  void stop();
  void stopTimer();
  void disableIRIn();
  void end();
  bool available();
  IRData* read();
  bool isIdle();
  bool decode();
  bool decode(decode_results* results);
  void resume();
  void blink13(bool on);
  void registerReceiveCompleteCallback(void (*fn)());
  const __FlashStringHelper* getProtocolString();
  const __FlashStringHelper* getProtocolString(decode_type_t protocol);
  void printActiveIRProtocols(Print* to);
  bool printIRResultShort(Print* to, bool gap = true, bool check = true);
  void printIRResultMinimal(Print* to);
  void printIRResultRawFormatted(Print* to, bool us = true);
  void printIRResultAsCVariables(Print* to);
  bool printIRSendUsage(Print* to);
  void compensateAndPrintIRResultAsCArray(Print* to, bool us = true);
  void compensateAndPrintIRResultAsPronto(Print* to, unsigned int khz = 38);
  void compensateAndStoreIRResultInArray(uint8_t* to);
};
class IRsend {
public:
  IRsend();
  IRsend(uint8_t pin);
#if defined(IR_SEND_PIN)
  void begin(int pin = IR_SEND_PIN);
#else
  void begin();
  void begin(uint8_t pin);
#endif
  void begin(bool feedback, uint8_t led = 0);
  void begin(uint8_t pin, bool feedback, uint8_t led = 0);
  void setSendPin(uint8_t pin);
  void enableIROut(unsigned int khz);
  void mark(unsigned int us);
  void space(unsigned int us);
  void IRLedOff();
  void ledOff();
  size_t write(IRData* data, int8_t repeats = 0);
  size_t write(decode_type_t protocol, uint16_t address, uint16_t command, int8_t repeats = 0);
  void sendNEC(uint32_t data, uint8_t bits);
  void sendNEC(uint16_t address, uint16_t command, int8_t repeats);
  void sendNECMSB(uint32_t data, uint8_t bits, bool repeat = false);
  void sendNECRaw(uint32_t raw, int8_t repeats = 0);
  void sendNECRepeat();
  void sendNEC2(uint16_t address, uint16_t command, int8_t repeats);
  void sendOnkyo(uint16_t address, uint16_t command, int8_t repeats);
  void sendApple(uint8_t address, uint8_t command, int8_t repeats);
  void sendSamsung(uint16_t address, uint16_t command, int8_t repeats);
  void sendSamsungLG(uint16_t address, uint16_t command, int8_t repeats);
  void sendSamsung48(uint16_t address, uint32_t command, int8_t repeats);
  void sendSAMSUNG(uint32_t data, uint8_t bits);
  void sendSony(uint32_t data, uint8_t bits);
  void sendSony(uint16_t address, uint8_t command, int8_t repeats, uint8_t bits = 12);
  void sendRC5(uint32_t data, uint8_t bits);
  void sendRC5(uint8_t address, uint8_t command, int8_t repeats, bool toggle = true);
  void sendRC6(uint32_t data, uint8_t bits);
  void sendRC6(uint8_t address, uint8_t command, int8_t repeats, bool toggle = true);
  void sendRC6A(uint8_t address, uint8_t command, int8_t repeats, uint16_t customer, bool toggle = true);
  void sendJVC(uint32_t address, uint8_t command, int8_t repeats);
  void sendLG(uint32_t data, uint8_t bits);
  void sendLG(uint8_t address, uint16_t command, int8_t repeats);
  void sendLG2(uint8_t address, uint16_t command, int8_t repeats);
  void sendPanasonic(uint16_t address, uint32_t data);
  void sendPanasonic(uint16_t address, uint8_t command, int8_t repeats);
  void sendKaseikyo(uint16_t address, uint8_t command, int8_t repeats, uint16_t vendor);
  void sendKaseikyo_Denon(uint16_t address, uint8_t command, int8_t repeats);
  void sendKaseikyo_Mitsubishi(uint16_t address, uint8_t command, int8_t repeats);
  void sendKaseikyo_Sharp(uint16_t address, uint8_t command, int8_t repeats);
  void sendKaseikyo_JVC(uint16_t address, uint8_t command, int8_t repeats);
  void sendDenon(uint32_t data, uint8_t bits);
  void sendDenon(uint8_t address, uint8_t command, int8_t repeats, bool sharp = false);
  void sendSharp(uint16_t address, uint16_t command);
  void sendSharp(uint8_t address, uint8_t command, int8_t repeats);
  void sendRaw(const uint16_t* us, uint16_t n, uint16_t khz);
  void sendRaw(const uint8_t* ticks, uint16_t n, uint16_t khz, int unit = 50);
  void sendRaw_P(const uint16_t* us, uint16_t n, uint16_t khz);
  void sendRaw_P(const uint8_t* ticks, uint16_t n, uint16_t khz, int unit = 50);
  void sendPronto(const char* code, int repeats = 0);
  void sendPronto(const __FlashStringHelper* code, int repeats = 0);
  void sendPulseDistanceWidth(uint8_t khz, uint16_t headerMark, uint16_t headerSpace, uint16_t oneMark, uint16_t oneSpace, uint16_t zeroMark, uint16_t zeroSpace, IRRawDataType data, uint8_t bits, bool highFirst, uint16_t period, int8_t repeats);
  void sendPulseDistanceWidthFromArray(uint8_t khz, uint16_t headerMark, uint16_t headerSpace, uint16_t oneMark, uint16_t oneSpace, uint16_t zeroMark, uint16_t zeroSpace, IRRawDataType* data, uint16_t bits, bool highFirst, uint16_t period, int8_t repeats);
};
extern IRrecv IrReceiver;
extern IRsend IrSender;
extern irparams_struct irparams;
void setLEDFeedback(bool on);
void setLEDFeedback(uint8_t pin, uint8_t on);
void setFeedbackLED(bool on);
void enableLEDFeedback();
void disableLEDFeedback();
const __FlashStringHelper* getProtocolString(decode_type_t protocol);
uint32_t bitreverse32Bit(uint32_t x);
void printActiveIRProtocols(Print* to);
void printIRResultShort(Print* to, IRData* data, bool gap = true);
// Which languages has the sketch asked for with #define DECODE_...? Without any of them: all.
#if defined(DECODE_NEC) || defined(DECODE_ONKYO)
#define _IR_NEC 0x708L
#else
#define _IR_NEC 0
#endif
#if defined(DECODE_KASEIKYO) || defined(DECODE_PANASONIC)
#define _IR_PANASONIC 0x1F800L
#else
#define _IR_PANASONIC 0
#endif
#if defined(DECODE_DENON)
#define _IR_DENON 0x800010L
#else
#define _IR_DENON 0
#endif
#if defined(DECODE_SONY)
#define _IR_SONY 0x1000000L
#else
#define _IR_SONY 0
#endif
#if defined(DECODE_RC5)
#define _IR_RC5 0x20000L
#else
#define _IR_RC5 0
#endif
#if defined(DECODE_RC6)
#define _IR_RC6 0xC0000L
#else
#define _IR_RC6 0
#endif
#if defined(DECODE_LG)
#define _IR_LG 0xC0
#else
#define _IR_LG 0
#endif
#if defined(DECODE_JVC)
#define _IR_JVC 0x20
#else
#define _IR_JVC 0
#endif
#if defined(DECODE_SAMSUNG)
#define _IR_SAMSUNG 0x700000L
#else
#define _IR_SAMSUNG 0
#endif
#if defined(DECODE_DISTANCE_WIDTH)
#define _IR_WIDTH 6
#else
#define _IR_WIDTH 0
#endif
#if defined(DECODE_HASH)
#define _IR_HASH 1
#else
#define _IR_HASH 0
#endif
#define _IR_CHOSEN (_IR_NEC | _IR_PANASONIC | _IR_DENON | _IR_SONY | _IR_RC5 | _IR_RC6 | _IR_LG | _IR_JVC | _IR_SAMSUNG | _IR_WIDTH | _IR_HASH)
#if defined(EXCLUDE_UNIVERSAL_PROTOCOLS)
#define _IR_ALL 0x1FFFFF8L
#else
#define _IR_ALL 0x1FFFFFFL
#endif
#if defined(IR_SEND_PIN)
#define _IR_SENDS IR_SEND_PIN
#elif defined(__AVR__)
#define _IR_SENDS 3
#elif defined(ESP32)
#define _IR_SENDS 4
#else
#define _IR_SENDS 16
#endif
int _irSetup(int pin, long which, int room, int gap, int excess, int duty);
int _irReady = _irSetup(_IR_SENDS, _IR_CHOSEN ? _IR_CHOSEN : _IR_ALL, RAW_BUFFER_LENGTH, RECORD_GAP_TICKS, MARK_EXCESS_MICROS, IR_SEND_DUTY_CYCLE_PERCENT);
)h"},
    {"IRremote.hpp", kHere, "", "#include <IRremote.h>\n"},
    {"PinDefinitionsAndMore.h", kHere, "", R"h(
#if defined(__AVR__)
#define IR_RECEIVE_PIN 2
#define IR_SEND_PIN 3
#define TONE_PIN 4
#define APPLICATION_PIN 5
#define ALTERNATIVE_IR_FEEDBACK_LED_PIN 6
#define _IR_TIMING_TEST_PIN 7
#elif defined(ESP32)
#define IR_RECEIVE_PIN 15
#define IR_SEND_PIN 4
#define TONE_PIN 27
#define APPLICATION_PIN 16
#else
#define IR_RECEIVE_PIN 15
#define IR_SEND_PIN 16
#define TONE_PIN 17
#define APPLICATION_PIN 18
#define ALTERNATIVE_IR_FEEDBACK_LED_PIN 19
#define _IR_TIMING_TEST_PIN 20
#endif
)h"},
};

}  // namespace

const std::vector<Book>& infraredBooks() { return kBooks; }

}  // namespace ckt
