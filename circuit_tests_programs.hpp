// =============================================================================
//  circuit_tests_programs.hpp  -  programs with a known result, for circuit_tests.cpp
// =============================================================================
//  What the simulated mini-computers print must be what the real thing prints.
//  These texts were made by the real thing: those of the Python programs by
//  CPython 3.11, those of the sketches by g++ with a stand-in for Arduino's
//  library. MicroPython's numbers and the 16-bit ones of an Uno were worked out by
//  the rules of the C++ standard and of the makers' own sources. The programs do
//  odd things on purpose: they are about the edges, not about good style.
// =============================================================================
#pragma once
#include "circuit/script.hpp"

struct Reference {
    const char*   name;
    ckt::Language language;
    int           intBits;
    const char*   text;
    const char*   prints;
};
static const Reference kReferences[] = {
    // ---- numbers and their texts
    {"numbers and their texts", ckt::Language::Python, 32,
    R"_(# numbers and their texts
import math
for x in (0, 1, -1, 7, -7, 255, 10 ** 15, -(10 ** 18), 2 ** 62, 0.0, -0.0, 0.1, 1.5, -2.5, 1e15, 1e16, 1e17, 123456789.123456789, 1e-4, 1e-5, 5e-324, 1.7976931348623157e308, 1 / 3, 100.0, 1e22, 1e23, float("inf"), float("-inf"), float("nan"), True, False, None):
    print(x, repr(x), str(x), bool(x), type(x).__name__)
for a, b in ((7, 2), (-7, 2), (7, -2), (-7, -2), (7.5, 2), (-7.5, 2), (7.5, -2), (0.3, 0.1), (1e300, 7), (5, 0.5), (True, 2), (2, 3.0), (6, 3), (-6, 3), (0, 5), (0.0, -5)):
    print(a, b, a + b, a - b, a * b, a / b, a // b, a % b, divmod(a, b), a == b, a < b, a != b, a >= b)
for a, b in ((2, 10), (2, -1), (2, 0.5), (-2, 3), (0, 0), (2.5, 2), (10, 18), (-1, 5), (4, 0.5), (0.0, 0), (1.1, 10), (9, -2)):
    print(a, b, a ** b, pow(a, b))
print(-2 ** 2, 2 ** 3 ** 2, (-8) // 3, -8 // 3, 2 ** -1, -2 ** -2)
for a, b in ((12, 10), (-12, 10), (255, 7), (0, 5), (1, 40), (-1, 3)):
    print(a & b, a | b, a ^ b, a << (b % 8), a >> (b % 8), ~a)
for x in (0.5, 1.5, 2.5, -0.5, -1.5, 2.675, 1.005, 1234.5678, 1e15, 0.05, 7, 12345):
    print(round(x), round(x, 1), round(x, 2), round(x, -1), round(x, 0), int(x), abs(-x), math.floor(x), math.ceil(x), math.trunc(x))
print(int("42"), int("-17"), int("  8 "), int("ff", 16), int("0x1F", 16), int("1010", 2), int("0b11", 0), int("0o17", 0), int("077", 8), int("1_000"), int(3.99), int(-3.99), int(True))
print(float("3.5"), float(" -2e3 "), float("1e-3"), float("inf"), float("-Infinity"), float(5), float(".5"), float("5."))
for bad in ("", "abc", "4.5", "1e3", "0x10", "--5", "1 2", "5a"):
    try:
        print(int(bad))
    except ValueError as e:
        print("int:", e)
    try:
        print(float(bad))
    except ValueError as e:
        print("float:", e)
print(bin(10), bin(-10), hex(255), hex(-255), oct(8), oct(0), hex(0), chr(65), chr(8364), ord("a"), ord("€"))
print(min(3, 1, 2), max(3, 1, 2), min([4, 2, 9]), max("hello"), min("b", "a"), max([1, 5, 3], key=lambda v: -v), min([], default=7), max((), default=None), sum([1, 2, 3], 10), sum([0.1] * 3), sum((1, 2.5)))
print(math.sqrt(16), math.pi, math.e, math.tau, math.inf, math.sin(1), math.cos(1), math.tan(1), math.asin(0.5), math.acos(0.5), math.atan(1), math.atan2(1, -1), math.exp(1), math.log(10), math.log(8, 2), math.log2(8), math.log10(1000), math.hypot(3, 4), math.degrees(math.pi), math.radians(180), math.fabs(-3), math.copysign(3, -0.0), math.fmod(-7, 3), math.gcd(12, 18), math.isnan(math.nan), math.isinf(math.inf), math.isfinite(1.0), math.pow(2, 10), math.factorial(10))
for f, x in ((math.sqrt, -1), (math.log, 0), (math.asin, 2)):
    try:
        print(f(x))
    except ValueError as e:
        print("ValueError", e)
for t in ("1 / 0", "1 // 0", "1 % 0", "1.0 / 0", "1.0 % 0", "0 ** -1"):
    try:
        if t == "1 / 0": 1 / 0
        if t == "1 // 0": 1 // 0
        if t == "1 % 0": 1 % 0
        if t == "1.0 / 0": 1.0 / 0
        if t == "1.0 % 0": 1.0 % 0
        if t == "0 ** -1": 0 ** -1
    except ZeroDivisionError as e:
        print(t, e)
print(1 < 2 < 3, 1 < 3 < 2, 1 == 1.0, 0.1 + 0.2 == 0.3, 3 > 2 > 1 > 0, 1 != 1, not 0, not "", not [0], 5 and 0, 5 or 0, 0 or None, "" or "x", None and 1)
print(1_000_000, 0xff, 0o17, 0b101, 1e3, 1.5e-3, .5, 5., 0xFF_FF)
print(7 if True else 8, [1, 2][True], "ab"[False], True + True, True * 5, -True, +True, ~True)
)_",
    R"_(0 0 0 False int
1 1 1 True int
-1 -1 -1 True int
7 7 7 True int
-7 -7 -7 True int
255 255 255 True int
1000000000000000 1000000000000000 1000000000000000 True int
-1000000000000000000 -1000000000000000000 -1000000000000000000 True int
4611686018427387904 4611686018427387904 4611686018427387904 True int
0.0 0.0 0.0 False float
-0.0 -0.0 -0.0 False float
0.1 0.1 0.1 True float
1.5 1.5 1.5 True float
-2.5 -2.5 -2.5 True float
1000000000000000.0 1000000000000000.0 1000000000000000.0 True float
1e+16 1e+16 1e+16 True float
1e+17 1e+17 1e+17 True float
123456789.12345679 123456789.12345679 123456789.12345679 True float
0.0001 0.0001 0.0001 True float
1e-05 1e-05 1e-05 True float
5e-324 5e-324 5e-324 True float
1.7976931348623157e+308 1.7976931348623157e+308 1.7976931348623157e+308 True float
0.3333333333333333 0.3333333333333333 0.3333333333333333 True float
100.0 100.0 100.0 True float
1e+22 1e+22 1e+22 True float
1e+23 1e+23 1e+23 True float
inf inf inf True float
-inf -inf -inf True float
nan nan nan True float
True True True True bool
False False False False bool
None None None False NoneType
7 2 9 5 14 3.5 3 1 (3, 1) False False True True
-7 2 -5 -9 -14 -3.5 -4 1 (-4, 1) False True True False
7 -2 5 9 -14 -3.5 -4 -1 (-4, -1) False False True True
-7 -2 -9 -5 14 3.5 3 -1 (3, -1) False True True False
7.5 2 9.5 5.5 15.0 3.75 3.0 1.5 (3.0, 1.5) False False True True
-7.5 2 -5.5 -9.5 -15.0 -3.75 -4.0 0.5 (-4.0, 0.5) False True True False
7.5 -2 5.5 9.5 -15.0 -3.75 -4.0 -0.5 (-4.0, -0.5) False False True True
0.3 0.1 0.4 0.19999999999999998 0.03 2.9999999999999996 2.0 0.09999999999999998 (2.0, 0.09999999999999998) False False True True
1e+300 7 1e+300 1e+300 7e+300 1.4285714285714286e+299 1.4285714285714286e+299 1.0 (1.4285714285714286e+299, 1.0) False False True True
5 0.5 5.5 4.5 2.5 10.0 10.0 0.0 (10.0, 0.0) False False True True
True 2 3 -1 2 0.5 0 1 (0, 1) False True True False
2 3.0 5.0 -1.0 6.0 0.6666666666666666 0.0 2.0 (0.0, 2.0) False True True False
6 3 9 3 18 2.0 2 0 (2, 0) False False True True
-6 3 -3 -9 -18 -2.0 -2 0 (-2, 0) False True True False
0 5 5 -5 0 0.0 0 0 (0, 0) False True True False
0.0 -5 -5.0 5.0 -0.0 -0.0 -0.0 -0.0 (-0.0, -0.0) False False True True
2 10 1024 1024
2 -1 0.5 0.5
2 0.5 1.4142135623730951 1.4142135623730951
-2 3 -8 -8
0 0 1 1
2.5 2 6.25 6.25
10 18 1000000000000000000 1000000000000000000
-1 5 -1 -1
4 0.5 2.0 2.0
0.0 0 1.0 1.0
1.1 10 2.5937424601000023 2.5937424601000023
9 -2 0.012345679012345678 0.012345679012345678
-4 512 -3 -3 0.5 -0.25
8 14 6 48 3 -13
0 -2 -2 -48 -3 11
7 255 248 32640 1 -256
0 5 5 0 0 -1
0 41 41 1 1 -2
3 -1 -4 -8 -1 0
0 0.5 0.5 0.0 0.0 0 0.5 0 1 0
2 1.5 1.5 0.0 2.0 1 1.5 1 2 1
2 2.5 2.5 0.0 2.0 2 2.5 2 3 2
0 -0.5 -0.5 -0.0 -0.0 0 0.5 -1 0 0
-2 -1.5 -1.5 -0.0 -2.0 -1 1.5 -2 -1 -1
3 2.7 2.67 0.0 3.0 2 2.675 2 3 2
1 1.0 1.0 0.0 1.0 1 1.005 1 2 1
1235 1234.6 1234.57 1230.0 1235.0 1234 1234.5678 1234 1235 1234
1000000000000000 1000000000000000.0 1000000000000000.0 1000000000000000.0 1000000000000000.0 1000000000000000 1000000000000000.0 1000000000000000 1000000000000000 1000000000000000
0 0.1 0.05 0.0 0.0 0 0.05 0 1 0
7 7 7 10 7 7 7 7 7 7
12345 12345 12345 12340 12345 12345 12345 12345 12345 12345
42 -17 8 255 31 10 3 15 63 1000 3 -3 1
3.5 -2000.0 0.001 inf -inf 5.0 0.5 5.0
int: invalid literal for int() with base 10: ''
float: could not convert string to float: ''
int: invalid literal for int() with base 10: 'abc'
float: could not convert string to float: 'abc'
int: invalid literal for int() with base 10: '4.5'
4.5
int: invalid literal for int() with base 10: '1e3'
1000.0
int: invalid literal for int() with base 10: '0x10'
float: could not convert string to float: '0x10'
int: invalid literal for int() with base 10: '--5'
float: could not convert string to float: '--5'
int: invalid literal for int() with base 10: '1 2'
float: could not convert string to float: '1 2'
int: invalid literal for int() with base 10: '5a'
float: could not convert string to float: '5a'
0b1010 -0b1010 0xff -0xff 0o10 0o0 0x0 A € 97 8364
1 3 2 o a 1 7 None 16 0.30000000000000004 3.5
4.0 3.141592653589793 2.718281828459045 6.283185307179586 inf 0.8414709848078965 0.5403023058681398 1.5574077246549023 0.5235987755982989 1.0471975511965979 0.7853981633974483 2.356194490192345 2.718281828459045 2.302585092994046 3.0 3.0 3.0 5.0 180.0 3.141592653589793 3.0 -3.0 -1.0 6 True True True 1024.0 3628800
ValueError math domain error
ValueError math domain error
ValueError math domain error
1 / 0 division by zero
1 // 0 integer division or modulo by zero
1 % 0 integer modulo by zero
1.0 / 0 float division by zero
1.0 % 0 float modulo
0 ** -1 0.0 cannot be raised to a negative power
True False True False True False True True False 0 5 None x None
1000000 255 15 5 1000.0 0.0015 0.5 5.0 65535
7 2 a 2 5 -1 1 -2
)_"},
    // ---- formatted numbers and texts
    {"formatted numbers and texts", ckt::Language::Python, 32,
    R"_(# how numbers and texts are formatted
for x in (0, 5, -5, 1234567, 3.14159, -2.5, 0.5, 1e10, 1.5e-7, 12345.678, 100.0):
    for f in ("", "5", "<8", ">8", "^8", "08", "+", " ", "+.2f", ".0f", ".3f", "10.2f", "<10.2f", "*^12.1f", ",", ",.2f", "e", ".2e", "g", ".3g", ".0e", "%", ".1%", "010.3f", "_>9"):
        print(f"{x:{f}}" if f else format(x), end="|")
    print()
for x in (0, 5, 255, -255, 65):
    for f in ("d", "b", "o", "x", "X", "#x", "#b", "#o", "08b", "#06x", "c", "5d", "+d", "_d", ",d", "04x", "<6x", "^#10x"):
        if f == "c" and x <= 0:
            continue
        print(f"{x:{f}}", end="|")
    print()
for s in ("", "a", "hello", "привет", "ö"):
    for f in ("", "8", "<8", ">8", "^8", "*^9", ".2", "8.3", "->6", "s", "10s", ".0"):
        print(f"{s:{f}}", end="|")
    print()
for bad, x in (("d", 1.5), ("d", "x"), (".2f", "x"), ("s", 5), ("x", 1.5), ("q", 1)):
    try:
        print(format(x, bad))
    except ValueError as e:
        print("ValueError")
name = "Ada"; n = 3.14159; d = {"k": 5}; l = [1, 2]
print(f"{name} {name!r} {name!s:>5} {n:.2f} {n:8.3f} {d['k']} {l[1]} {len(l)} {{}} {{{name}}} {n=} {name=} {1 + 2} {'q'} {n if n > 3 else 0:.1f} {l} {d}")
w = 10; p = 3
print(f"{n:{w}.{p}f}|{name:>{w}}|{name:{'<'}{w}}|")
print("%d %5d %-5d| %05d %+d %x %X %o %c %s %r %% %.2f %8.3f %-8.2f| %e %g %s" % (5, 42, 42, 42, 42, 255, 255, 8, "z", "str", "rep", 3.14159, 2.5, 2.5, 12345.678, 0.0001, [1, 2]))
print("%s" % 5, "%s %s" % ("a", 1.5), "%d%%" % 50, "%5s|%-5s|%.1s" % ("ab", "ab", "xyz"), "%d" % 3.99, "%i" % 7, "%s" % None, "%s" % (1,))
print("{} {} {}".format(1, "a", 2.5), "{0} {1} {0}".format("x", "y"), "{a} {b:.2f}".format(a=1, b=2), "{:>5}|{:<5}|{:^5}|".format(1, 2, 3), "{!r} {:,}".format("q", 10 ** 6), "{{}}".format(), "{:08.3f}".format(3.14159), "{0:.1f} {0:e}".format(5.0))
print(str(1.0), str(100000.0), str(1e5), 1e100, 1.0e-10, 123456789012345680.0, 0.1 + 0.7, 1 / 7, 2 / 3 * 3)
print([1.0, "a", None, True, (1,), (), {}, {"a": [1]}, "it's", 'say "hi"', "both ' and \"", "tab\t", "nl\n", "back\\slash", "ö", "\x01"])
print(repr("a\r\n\t\0b"), "a\tb", 'x' "y" 'z', """three
lines""", r"raw\n", "\x41\u00e9", "b")
print("a", "b", sep="", end="!\n")
print("a", "b", 1, 2.0, sep=", ")
print()
print("no newline", end="")
print("", "x", "", sep="-")
print(str([]), str(()), str({}), str([[]]), str("a"), repr("a"), str(None), len(str(10 ** 18)))
)_",
    "0|    0|0       |       0|   0    |00000000|+0| 0|+0.00|0|0.000|      0.00|0.00      |****0.0*****|0|0.00|0.000000e+00|0.00e+00|0|0|0e+00|0.000000%|0.0%|000000.000|________0|\n"
    "5|    5|5       |       5|   5    |00000005|+5| 5|+5.00|5|5.000|      5.00|5.00      |****5.0*****|5|5.00|5.000000e+00|5.00e+00|5|5|5e+00|500.000000%|500.0%|000005.000|________5|\n"
    "-5|   -5|-5      |      -5|   -5   |-0000005|-5|-5|-5.00|-5|-5.000|     -5.00|-5.00     |****-5.0****|-5|-5.00|-5.000000e+00|-5.00e+00|-5|-5|-5e+00|-500.000000%|-500.0%|-00005.000|_______-5|\n"
    "1234567|1234567|1234567 | 1234567|1234567 |01234567|+1234567| 1234567|+1234567.00|1234567|1234567.000|1234567.00|1234567.00|*1234567.0**|1,234,567|1,234,567.00|1.234567e+06|1.23e+06|1.23457e+06|1.23e+06|1e+06|123456700.000000%|123456700.0%|1234567.000|__1234567|\n"
    "3.14159|3.14159|3.14159 | 3.14159|3.14159 |03.14159|+3.14159| 3.14159|+3.14|3|3.142|      3.14|3.14      |****3.1*****|3.14159|3.14|3.141590e+00|3.14e+00|3.14159|3.14|3e+00|314.159000%|314.2%|000003.142|__3.14159|\n"
    "-2.5| -2.5|-2.5    |    -2.5|  -2.5  |-00002.5|-2.5|-2.5|-2.50|-2|-2.500|     -2.50|-2.50     |****-2.5****|-2.5|-2.50|-2.500000e+00|-2.50e+00|-2.5|-2.5|-2e+00|-250.000000%|-250.0%|-00002.500|_____-2.5|\n"
    "0.5|  0.5|0.5     |     0.5|  0.5   |000000.5|+0.5| 0.5|+0.50|0|0.500|      0.50|0.50      |****0.5*****|0.5|0.50|5.000000e-01|5.00e-01|0.5|0.5|5e-01|50.000000%|50.0%|000000.500|______0.5|\n"
    "10000000000.0|10000000000.0|10000000000.0|10000000000.0|10000000000.0|10000000000.0|+10000000000.0| 10000000000.0|+10000000000.00|10000000000|10000000000.000|10000000000.00|10000000000.00|10000000000.0|10,000,000,000.0|10,000,000,000.00|1.000000e+10|1.00e+10|1e+10|1e+10|1e+10|1000000000000.000000%|1000000000000.0%|10000000000.000|10000000000.0|\n"
    "1.5e-07|1.5e-07|1.5e-07 | 1.5e-07|1.5e-07 |01.5e-07|+1.5e-07| 1.5e-07|+0.00|0|0.000|      0.00|0.00      |****0.0*****|1.5e-07|0.00|1.500000e-07|1.50e-07|1.5e-07|1.5e-07|1e-07|0.000015%|0.0%|000000.000|__1.5e-07|\n"
    "12345.678|12345.678|12345.678|12345.678|12345.678|12345.678|+12345.678| 12345.678|+12345.68|12346|12345.678|  12345.68|12345.68  |**12345.7***|12,345.678|12,345.68|1.234568e+04|1.23e+04|12345.7|1.23e+04|1e+04|1234567.800000%|1234567.8%|012345.678|12345.678|\n"
    "100.0|100.0|100.0   |   100.0| 100.0  |000100.0|+100.0| 100.0|+100.00|100|100.000|    100.00|100.00    |***100.0****|100.0|100.00|1.000000e+02|1.00e+02|100|100|1e+02|10000.000000%|10000.0%|000100.000|____100.0|\n"
    "0|0|0|0|0|0x0|0b0|0o0|00000000|0x0000|    0|+0|0|0|0000|0     |   0x0    |\n"
    "5|101|5|5|5|0x5|0b101|0o5|00000101|0x0005|\005|    5|+5|5|5|0005|5     |   0x5    |\n"
    "255|11111111|377|ff|FF|0xff|0b11111111|0o377|11111111|0x00ff|ÿ|  255|+255|255|255|00ff|ff    |   0xff   |\n"
    "-255|-11111111|-377|-ff|-FF|-0xff|-0b11111111|-0o377|-11111111|-0x0ff| -255|-255|-255|-255|-0ff|-ff   |  -0xff   |\n"
    "65|1000001|101|41|41|0x41|0b1000001|0o101|01000001|0x0041|A|   65|+65|65|65|0041|41    |   0x41   |\n"
    "|        |        |        |        |*********||        |------||          ||\n"
    "a|a       |a       |       a|   a    |****a****|a|a       |-----a|a|a         ||\n"
    "hello|hello   |hello   |   hello| hello  |**hello**|he|hel     |-hello|hello|hello     ||\n"
    "привет|привет  |привет  |  привет| привет |*привет**|пр|при     |привет|привет|привет    ||\n"
    "ö|ö       |ö       |       ö|   ö    |****ö****|ö|ö       |-----ö|ö|ö         ||\n"
    "ValueError\n"
    "ValueError\n"
    "ValueError\n"
    "ValueError\n"
    "ValueError\n"
    "ValueError\n"
    "Ada 'Ada'   Ada 3.14    3.142 5 2 2 {} {Ada} n=3.14159 name='Ada' 3 q 3.1 [1, 2] {'k': 5}\n"
    "     3.142|       Ada|Ada       |\n"
    "5    42 42   | 00042 +42 ff FF 10 z str 'rep' % 3.14    2.500 2.50    | 1.234568e+04 0.0001 [1, 2]\n"
    "5 a 1.5 50%    ab|ab   |x 3 7 None 1\n"
    "1 a 2.5 x y x 1 2.00     1|2    |  3  | 'q' 1,000,000 {} 0003.142 5.0 5.000000e+00\n"
    "1.0 100000.0 100000.0 1e+100 1e-10 1.2345678901234568e+17 0.7999999999999999 0.14285714285714285 2.0\n"
    "[1.0, 'a', None, True, (1,), (), {}, {'a': [1]}, \"it's\", 'say \"hi\"', 'both \\' and \"', 'tab\\t', 'nl\\n', 'back\\\\slash', 'ö', '\\x01']\n"
    "'a\\r\\n\\t\\x00b' a\011b xyz three\n"
    "lines raw\\n Aé b\n"
    "ab!\n"
    "a, b, 1, 2.0\n"
    "\n"
    "no newline-x-\n"
    "[] () {} [[]] a 'a' None 19\n"},
    // ---- lists, tuples, slices
    {"lists, tuples, slices", ckt::Language::Python, 32,
    R"_(# lists, tuples, slices, comprehensions
a = [5, 3, 8, 1, 9, 2]
print(a[0], a[-1], a[1:3], a[:2], a[-2:], a[::2], a[::-1], a[4:1:-1], a[10:], a[-100:2], a[3:3], a[-3:-1], a[5::-2])
b = a[:]
b.append(7); b.extend([1, 2]); b.extend("xy"); b.insert(0, "first"); b.insert(-1, "nearly"); b.insert(100, "end")
print(b, len(b), b.count(1), b.index(8), b.pop(), b.pop(0), b.pop(-2), b)
b.remove(1); print(b); b.reverse(); print(b); del b[0]; print(b); b[0] = "new"; print(b); b.clear(); print(b)
for f, arg in ((lambda: a.index(99), 0), (lambda: a.pop(99), 0), (lambda: a.remove(99), 0), (lambda: a[99], 0), (lambda: [].pop(), 0)):
    try:
        f()
    except (ValueError, IndexError) as e:
        print(type(e).__name__, e)
print(sorted(a), sorted(a, reverse=True), sorted(a, key=lambda x: -x), sorted("hello"), sorted(["b", "A", "c"], key=str.lower), sorted([(2, "b"), (1, "z"), (2, "a")]), sorted({"b": 1, "a": 2}))
c = a[:]; c.sort(); print(c); c.sort(reverse=True); print(c); c.sort(key=lambda x: x % 3); print(c)
print([1, 2] + [3], [0] * 3, 3 * [1, 2], [1, 2] == [1, 2], [1, 2] < [1, 3], [1] < [1, 0], (1, 2) < (2,), [] < [0], 3 in a, 99 not in a, [1, [2, [3]]], (1,), (1, 2, 3)[1:], tuple([1, 2]), list((3, 4)), list("abc"), tuple("ab"))
x, y = 1, 2; x, y = y, x; print(x, y)
p, *q, r = range(6); print(p, q, r); *s, t = "abc"; print(s, t); (u, v), w = (1, 2), 3; print(u, v, w); [g, h] = [7, 8]; print(g, h)
for bad in (lambda: tuple([1]) + [1], lambda: [1] + 1, lambda: "a" + 1, lambda: 1 + "a", lambda: [1, 2] < [1, "a"], lambda: len(5), lambda: "a" * "b", lambda: -"a", lambda: 5[0], lambda: None + 1, lambda: 5()):
    try:
        bad()
    except TypeError as e:
        print("TypeError", e)
try:
    x, y = 1, 2, 3
except ValueError as e:
    print(e)
try:
    x, y, z = 1, 2
except ValueError as e:
    print(e)
print([x * x for x in range(6)], [x for x in range(20) if x % 3 == 0 if x % 2], [(x, y) for x in range(3) for y in range(x)], [[i * j for j in range(3)] for i in range(3)], {x: x * x for x in range(4)}, sum(x for x in range(5)), max(x * 2 for x in (1, 3, 2)), list(x + 1 for x in (1, 2)))
print(list(range(5)), list(range(2, 8, 3)), list(range(5, 0, -2)), list(range(0)), len(range(0, 10, 3)), 4 in range(0, 10, 2), range(3), range(1, 5, 2), list(reversed(range(4))), range(10)[3], range(10)[-1], range(0, 20, 5)[2])
print(list(enumerate("ab")), list(enumerate("ab", 1)), list(zip([1, 2, 3], "ab")), list(zip()), list(map(str, [1, 2])), list(map(lambda a, b: a + b, [1, 2], [10, 20])), list(filter(None, [0, 1, "", "a"])), list(filter(lambda v: v > 1, [1, 2, 3])), list(reversed([1, 2, 3])), any([]), all([]), any([0, 1]), all([1, 0]))
it = iter([1, 2]); print(next(it), next(it), next(it, "none"))
try:
    next(it)
except StopIteration:
    print("StopIteration")
z = [1, 2, 3]; z += [4]; z *= 2; print(z); m = z; m[0] = 99; print(z[0], m is z, z[:] is z, z == z[:])
t = (1, [2]); t[1].append(3); print(t, t.count(1), t.index([2, 3]))
try:
    t[0] = 5
except TypeError as e:
    print(e)
grid = [[0] * 3 for _ in range(2)]; grid[1][2] = 5; print(grid, len(grid), sum(map(sum, grid)))
n = 0
for i in range(10):
    if i == 3: continue
    if i == 7: break
    n += i
else:
    print("no")
print(n, i)
for i in []: pass
else: print("else of an empty for")
while n > 0:
    n -= 5
else:
    print("else of while", n)
l = [3, 1, 2]
for v in l:
    if v == 1: l.append(9)
print(l)
)_",
    R"_(5 2 [3, 8] [5, 3] [9, 2] [5, 8, 9] [2, 9, 1, 8, 3, 5] [9, 1, 8] [] [5, 3] [] [1, 9] [2, 1, 3]
[5, 3, 8, 1, 9, 2, 7, 1, 2, 'x', 'y'] 14 2 3 end first nearly [5, 3, 8, 1, 9, 2, 7, 1, 2, 'x', 'y']
[5, 3, 8, 9, 2, 7, 1, 2, 'x', 'y']
['y', 'x', 2, 1, 7, 2, 9, 8, 3, 5]
['x', 2, 1, 7, 2, 9, 8, 3, 5]
['new', 2, 1, 7, 2, 9, 8, 3, 5]
[]
ValueError 99 is not in list
IndexError pop index out of range
ValueError list.remove(x): x not in list
IndexError list index out of range
IndexError pop from empty list
[1, 2, 3, 5, 8, 9] [9, 8, 5, 3, 2, 1] [9, 8, 5, 3, 2, 1] ['e', 'h', 'l', 'l', 'o'] ['A', 'b', 'c'] [(1, 'z'), (2, 'a'), (2, 'b')] ['a', 'b']
[1, 2, 3, 5, 8, 9]
[9, 8, 5, 3, 2, 1]
[9, 3, 1, 8, 5, 2]
[1, 2, 3] [0, 0, 0] [1, 2, 1, 2, 1, 2] True True True True True True True [1, [2, [3]]] (1,) (2, 3) (1, 2) [3, 4] ['a', 'b', 'c'] ('a', 'b')
2 1
0 [1, 2, 3, 4] 5
['a', 'b'] c
1 2 3
7 8
TypeError can only concatenate tuple (not "list") to tuple
TypeError can only concatenate list (not "int") to list
TypeError can only concatenate str (not "int") to str
TypeError unsupported operand type(s) for +: 'int' and 'str'
TypeError '<' not supported between instances of 'int' and 'str'
TypeError object of type 'int' has no len()
TypeError can't multiply sequence by non-int of type 'str'
TypeError bad operand type for unary -: 'str'
TypeError 'int' object is not subscriptable
TypeError unsupported operand type(s) for +: 'NoneType' and 'int'
TypeError 'int' object is not callable
too many values to unpack (expected 2)
not enough values to unpack (expected 3, got 2)
[0, 1, 4, 9, 16, 25] [3, 9, 15] [(1, 0), (2, 0), (2, 1)] [[0, 0, 0], [0, 1, 2], [0, 2, 4]] {0: 0, 1: 1, 2: 4, 3: 9} 10 6 [2, 3]
[0, 1, 2, 3, 4] [2, 5] [5, 3, 1] [] 4 True range(0, 3) range(1, 5, 2) [3, 2, 1, 0] 3 9 10
[(0, 'a'), (1, 'b')] [(1, 'a'), (2, 'b')] [(1, 'a'), (2, 'b')] [] ['1', '2'] [11, 22] [1, 'a'] [2, 3] [3, 2, 1] False True True False
1 2 none
StopIteration
[1, 2, 3, 4, 1, 2, 3, 4]
99 True False True
(1, [2, 3]) 1 1
'tuple' object does not support item assignment
[[0, 0, 0], [0, 0, 5]] 2 5
18 7
else of an empty for
else of while -2
[3, 1, 2, 9]
)_"},
    // ---- dicts and texts
    {"dicts and texts", ckt::Language::Python, 32,
    R"_(# dicts, nested data, texts character by character
d = {"b": 2, "a": 1}
print(d["b"], d.get("x"), d.get("x", 0), d.get("a", 9), "a" in d, 1 in d, len(d), list(d), list(d.keys()), list(d.values()), list(d.items()))
d["c"] = 3; d["a"] += 10; print(d); del d["b"]; print(d, d.pop("a"), d.pop("zz", "none"), d)
print(d.setdefault("c", 5), d.setdefault("n", []), d); d["n"].append(1); print(d)
d.update({"c": 7, "z": 8}); d.update(q=9); d.update([("r", 1), ("s", 2)]); print(d)
e = d.copy(); e["c"] = 0; print(d["c"], e["c"], d == e, {"a": 1, "b": 2} == {"b": 2, "a": 1}, {} == {}, {1: 1} != {1: 1.0})
for k in d: print(k, end=" ")
for k, v in d.items(): print(k, "=", v, end="; ")
print()
print({k: v for k, v in zip("abc", range(3))}, dict([(1, 2), (3, 4)]), dict(a=1, b=2), dict(zip([1, 2], "xy")), dict({"k": 1}), dict())
print(sorted(d.items(), key=lambda kv: str(kv[1])), max({"a": 3, "b": 5}, key=lambda k: {"a": 3, "b": 5}[k]), sum({1: 2, 3: 4}), min({5: 1, 2: 9}))
for f in (lambda: d["nope"], lambda: {}[0], lambda: {(1, 2): 3}[(1, 3)], lambda: {}.pop("x")):
    try:
        f()
    except KeyError as x:
        print("KeyError:", x, x.args)
n = {"list": [1, {"deep": (1, 2)}], "t": (1, "a"), 5: None, 1.5: True, None: 0, True: "yes"}
print(n, n["list"][1]["deep"][0], n[1], n[None], n[1.0], len(n))
n["list"][1]["deep"] = "changed"; print(n["list"], n.get("list")[0])
d = {}
for w in "the cat and the dog and the bird".split(): d[w] = d.get(w, 0) + 1
print(d, sorted(d, key=d.get, reverse=True)[:2], [w for w, c in d.items() if c > 1])
d.clear(); print(d, bool(d), bool({1: 1}))
s = "Hello, World"
print([c for c in s if c in "HW"], s[0], s[-1], s[7:], s[:-7], s[::3], len(s), s * 2, "=" * 10, s + "!", "lo" in s, "x" not in s)
for i, c in enumerate("añb"): print(i, c, ord(c), end="; ")
print()
print(s.upper(), s.lower(), "hello world".title(), "hELLO".capitalize(), s.replace("l", "L"), s.replace("l", "L", 1), s.count("l"), s.count("l", 4), s.count("l", 0, 4), s.startswith("Hell"), s.startswith("World", 7), s.endswith("ld"), s.endswith(("x", "d")), s.startswith(("a", "H")))
print("a-b-c".split("-"), "a-b-c".split("-", 1), " a  b ".split(), "abc".split("x"), "".split(), "".split(","), "a,b;c".replace(";", ",").split(","), "one\ntwo".splitlines(), ",".join(["a", "b"]), "".join(["x", "y"]), "-".join("abc"))
print("5".isdigit(), "5a".isdigit(), "".isdigit(), "abc".isalpha(), "ab1".isalnum(), "  ".isspace(), "a b".isalpha(), "ä".isalpha(), "12".isnumeric())
print("x".center(5, "*"), "x".ljust(3) + "|", "x".rjust(3), "7".zfill(3), "-7".zfill(4), "ab".center(5), "abc".center(2), "x".rjust(4, "0"))
print("a" < "b", "a" < "B", "abc" < "abd", "" < "a", "Z" < "a", "10" < "9", "a" == "a", "ab" > "a", "é" > "z")
for f in (lambda: "abc"[5], lambda: "abc".index("z"), lambda: ",".join([1, 2]), lambda: int("x"), lambda: "a".foo(), lambda: "abc" + 5, lambda: "%d" % "x", lambda: "%d %d" % (1,), lambda: "%d" % (1, 2), lambda: "{} {}".format(1), lambda: chr(-1), lambda: ord("ab")):
    try:
        print(f())
    except Exception as x:
        print(type(x).__name__)
t = "abc"
try:
    t[0] = "x"
except TypeError as x:
    print(x)
print("tab\there", "quote\"s", 'it\'s', "back\\", "a\
b", "uni\u00e9", """triple "quoted" text""", 'a' 'b')
print(str(123)[::-1], str(3.0), str(1e3), "%.3f" % 2.0, "aXbX".split("X"), "x=1;y=2".split(";")[1].split("=")[1])
)_",
    "2 None 0 1 True False 2 ['b', 'a'] ['b', 'a'] [2, 1] [('b', 2), ('a', 1)]\n"
    "{'b': 2, 'a': 11, 'c': 3}\n"
    "{'c': 3} 11 none {'c': 3}\n"
    "3 [] {'c': 3, 'n': []}\n"
    "{'c': 3, 'n': [1]}\n"
    "{'c': 7, 'n': [1], 'z': 8, 'q': 9, 'r': 1, 's': 2}\n"
    "7 0 False True True False\n"
    "c n z q r s c = 7; n = [1]; z = 8; q = 9; r = 1; s = 2; \n"
    "{'a': 0, 'b': 1, 'c': 2} {1: 2, 3: 4} {'a': 1, 'b': 2} {1: 'x', 2: 'y'} {'k': 1} {}\n"
    "[('r', 1), ('s', 2), ('c', 7), ('z', 8), ('q', 9), ('n', [1])] b 4 2\n"
    "KeyError: 'nope' ('nope',)\n"
    "KeyError: 0 (0,)\n"
    "KeyError: (1, 3) ((1, 3),)\n"
    "KeyError: 'x' ('x',)\n"
    "{'list': [1, {'deep': (1, 2)}], 't': (1, 'a'), 5: None, 1.5: True, None: 0, True: 'yes'} 1 yes 0 yes 6\n"
    "[1, {'deep': 'changed'}] 1\n"
    "{'the': 3, 'cat': 1, 'and': 2, 'dog': 1, 'bird': 1} ['the', 'and'] ['the', 'and']\n"
    "{} False True\n"
    "['H', 'W'] H d World Hello Hl r 12 Hello, WorldHello, World ========== Hello, World! True True\n"
    "0 a 97; 1 ñ 241; 2 b 98; \n"
    "HELLO, WORLD hello, world Hello World Hello HeLLo, WorLd HeLlo, World 3 1 2 True True True True True\n"
    "['a', 'b', 'c'] ['a', 'b-c'] ['a', 'b'] ['abc'] [] [''] ['a', 'b', 'c'] ['one', 'two'] a,b xy a-b-c\n"
    "True False False True True True False True True\n"
    "**x** x  |   x 007 -007   ab  abc 000x\n"
    "True False True True True True True True True\n"
    "IndexError\n"
    "ValueError\n"
    "TypeError\n"
    "ValueError\n"
    "AttributeError\n"
    "TypeError\n"
    "TypeError\n"
    "TypeError\n"
    "TypeError\n"
    "IndexError\n"
    "ValueError\n"
    "TypeError\n"
    "'str' object does not support item assignment\n"
    "tab\011here quote\"s it's back\\ ab unié triple \"quoted\" text ab\n"
    "321 3.0 1000.0 2.000 ['a', 'b', ''] 2\n"},
    // ---- functions, classes, exceptions
    {"functions, classes, exceptions", ckt::Language::Python, 32,
    R"_(# functions, classes, exceptions
def f(a, b=2, *args): return (a, b, args)
print(f(1), f(1, 3), f(1, 2, 3, 4), f(b=5, a=6), f(*[1, 2, 3]))
def g(n):
    if n <= 1: return 1
    return n * g(n - 1)
print(g(10), (lambda x, y=3: x * y)(2), (lambda: None)())
def outer():
    n = 0
    def inc(by=1):
        nonlocal n
        n += by
        return n
    return inc
i1, i2 = outer(), outer()
print(i1(), i1(), i2(), i1(5))
total = 0
def add(x):
    global total
    total += x
add(3); add(4); print(total)
def nothing(): pass
print(nothing(), nothing() is None)
def many(): return 1, "a", [2]
a, b, c = many(); print(a, b, c, many())
fs = [lambda i=i: i * i for i in range(4)]; print([k() for k in fs])
gs = [lambda: i for i in range(4)]; print([k() for k in gs])
for bad in (lambda: f(), lambda: f(1, c=2), lambda: g(1, 2), lambda: nothing(1), lambda: f(1, a=2)):
    try:
        bad()
    except TypeError as e:
        print(e)
class Animal:
    kind = "animal"
    count = 0
    def __init__(self, name, sound="..."):
        self.name = name
        self.sound = sound
        Animal.count += 1
    def speak(self):
        return self.name + " says " + self.sound
    def __str__(self):
        return "<" + self.name + ">"
class Dog(Animal):
    kind = "dog"
    def __init__(self, name):
        super().__init__(name, "Woof")
        self.tricks = []
    def add(self, trick):
        self.tricks.append(trick)
        return self
    def speak(self):
        return super().speak() + "!"
x, y = Animal("Cat", "Meow"), Dog("Rex")
print(x.speak(), y.speak(), x, y, str(y), f"{y}", [str(x)], Animal.count, x.kind, y.kind, Dog.count)
print(y.add("sit").add("roll").tricks, isinstance(y, Dog), isinstance(y, Animal), isinstance(x, Dog), isinstance(5, int), isinstance(True, int), isinstance("a", (int, str)), type(y).__name__, type(y) == Dog)
y.new = 5; print(y.new, hasattr(y, "new"), hasattr(x, "new"), getattr(x, "new", "no"), getattr(x, "name")); Dog.kind = "hound"; print(y.kind, x.kind)
m = y.speak; print(m())
try:
    print(x.nope)
except AttributeError as e:
    print(e)
class E(Exception): pass
class F(E):
    def __init__(self, code):
        super().__init__("code " + str(code))
        self.code = code
def risky(k):
    try:
        if k == 0: return "fine"
        if k == 1: raise ValueError("bad value")
        if k == 2: raise F(42)
        if k == 3: raise E
        if k == 4: [][1]
        if k == 5: {}["k"]
        if k == 6: raise KeyError("key")
    except ValueError as e:
        return "V " + str(e)
    except F as e:
        return "F " + str(e) + " " + str(e.code)
    except (E, IndexError) as e:
        return "E " + type(e).__name__ + " " + str(e) + "|"
    except LookupError as e:
        return "L " + repr(str(e))
    else:
        return "else"
    finally:
        print("finally", k, end=" ")
print([risky(k) for k in range(8)])
def nested():
    try:
        try:
            1 / 0
        finally:
            print("inner")
    except ZeroDivisionError as e:
        print("outer", e)
        try:
            raise RuntimeError("again") from e
        except RuntimeError as r:
            print(r)
nested()
def loop():
    out = []
    for i in range(5):
        try:
            if i == 1: continue
            if i == 3: break
            out.append(i)
        finally:
            out.append("f" + str(i))
    return out
print(loop())
try:
    assert 1 == 2, "math"
except AssertionError as e:
    print("assert", e)
try:
    try:
        raise ValueError("first")
    except ValueError:
        raise
except ValueError as e:
    print("again", e, e.args)
class Ctx:
    def __enter__(self): print("enter"); return self
    def __exit__(self, a, b, c): print("exit", a is None); return True
with Ctx() as q:
    print("in")
    raise ValueError("swallowed")
print("after")
def gen_sum(n, acc=0):
    while n:
        acc, n = acc + n, n - 1
    return acc
print(gen_sum(100), max(map(gen_sum, [1, 5, 3])), sorted([3, 1, 2], key=lambda v: (v % 2, -v)))
print(callable(f), callable(5), callable(Dog), f.__name__, Dog.__name__, int("5") + float("2.5"))
v = 5
def shadow():
    v = 6
    return v
print(shadow(), v)
def late():
    return later
later = "defined later"; print(late())
try:
    def early():
        print(w)
        w = 1
    early()
except UnboundLocalError as e:
    print(type(e).__name__)
print(1 if v > 3 else 2, "yes" if not [] else "no", v == 5 and "five" or "other")
class G(Exception):
    def __init__(self, code):
        self.code = code
class H(E):
    def __init__(self, code):
        Exception.__init__(self, "H", code)
class J(Animal):
    def __init__(self):
        Animal.__init__(self, "J")
        self.me = self.__class__.__name__
class K:
    def __init__(self): super().__init__()
for c in (G, H):
    try:
        raise c(7)
    except Exception as e:
        print(e, e.args, e.__class__.__name__, repr(str(e)))
print(J().me, J().name, J().__class__ == J, K().__class__.__name__)
try:
    K(1)
except TypeError as e:
    print(e)
class L: pass
try:
    L(1)
except TypeError as e:
    print(e)
class M:
    def __init__(self): super().__init__(5)
try:
    M()
except TypeError as e:
    print(e)
)_",
    R"_((1, 2, ()) (1, 3, ()) (1, 2, (3, 4)) (6, 5, ()) (1, 2, (3,))
3628800 6 None
1 2 1 7
7
None True
1 a [2] (1, 'a', [2])
[0, 1, 4, 9]
[3, 3, 3, 3]
f() missing 1 required positional argument: 'a'
f() got an unexpected keyword argument 'c'
g() takes 1 positional argument but 2 were given
nothing() takes 0 positional arguments but 1 was given
f() got multiple values for argument 'a'
Cat says Meow Rex says Woof! <Cat> <Rex> <Rex> <Rex> ['<Cat>'] 2 animal dog 2
['sit', 'roll'] True True False True True True Dog True
5 True False no Cat
hound animal
Rex says Woof!
'Animal' object has no attribute 'nope'
finally 0 finally 1 finally 2 finally 3 finally 4 finally 5 finally 6 finally 7 ['fine', 'V bad value', 'F code 42 42', 'E E |', 'E IndexError list index out of range|', 'L "\'k\'"', 'L "\'key\'"', 'else']
inner
outer division by zero
again
[0, 'f0', 'f1', 2, 'f2', 'f3']
assert math
again first ('first',)
enter
in
exit False
after
5050 15 [2, 3, 1]
True False True f Dog 7.5
6 5
defined later
UnboundLocalError
1 yes five
7 (7,) G '7'
('H', 7) ('H', 7) H "('H', 7)"
J J True K
K.__init__() takes 1 positional argument but 2 were given
L() takes no arguments
object.__init__() takes exactly one argument (the instance to initialize)
)_"},
    // ---- modules, time and dates
    {"modules, time and dates", ckt::Language::Python, 32,
    R"_(# the smaller modules, time and dates, numbers of all kinds
import time, math, random, sys, os
import statistics
from collections import deque
from math import floor as down, pi
import time as clock
print(time.strftime("%Y-%m-%d %H:%M:%S|%d/%m/%y|%A %a %B %b|%I:%M %p|%j|%%|%F|%T|%R|%D|%x|%X|%c|%e|%w|%u", (2024, 2, 29, 15, 4, 5, 3, 60, 0)))
g = time.gmtime(1000000000); print(g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g.tm_year, g.tm_hour, g.tm_yday, time.strftime("%H:%M", g))
for t in (0, 86399, 951782400, 951868800, 4102444800, 1709164800): print(tuple(time.gmtime(t)))
q = deque([1, 2, 3], maxlen=3); q.append(4); print(q, list(q), len(q), q[0], q[-1]); q.appendleft(0); print(q, q.popleft(), q.pop(), q); q.extend([7, 8, 9]); print(q, sum(q), max(q), 8 in q); q.clear(); print(q, deque("ab"))
for f in (lambda: deque().popleft(), lambda: deque().pop()):
    try: f()
    except IndexError as e: print(e)
print(statistics.mean([1, 2, 3, 4]), statistics.mean([0.1, 0.2, 0.3]), statistics.mean([1, 2]), statistics.median([1, 3, 2]), statistics.median([4, 1, 3, 2]), statistics.median([1.5]), statistics.stdev([2, 4, 4, 4, 5, 5, 7, 9]), statistics.stdev([1.5, 2.5]))
try: statistics.mean([])
except statistics.StatisticsError as e: print(e)
print(math.fsum([0.1] * 10), sum([0.1] * 10), math.fsum([1e16, 1, -1e16]), math.fsum([1e100, 1.0, -1e100, 1e-100]), math.fsum([]))
print(math.gcd(12, 18), math.gcd(0, 5), math.gcd(-4, 6), math.factorial(0), math.factorial(20), math.isclose(1, 1 + 1e-10), math.isclose(1, 1.1), math.isclose(0, 1e-12), math.isclose(0, 1e-12, abs_tol=1e-9), math.isfinite(math.inf), math.asinh(1), math.acosh(2), math.atanh(0.5), math.erf(0.5), math.erfc(0.5), math.expm1(1e-5), math.log1p(1e-5))
print(down(2.7), pi, clock is time)
random.seed(5)
r = [random.randint(1, 6) for _ in range(200)]; print(min(r), max(r), all(isinstance(x, int) for x in r))
r = [random.randrange(0, 10, 3) for _ in range(100)]; print(sorted({k: 0 for k in r}))
r = [random.randrange(10, 0, -4) for _ in range(100)]; print(sorted({k: 0 for k in r}))
r = [random.uniform(2, 3) for _ in range(100)]; print(2 <= min(r) < max(r) <= 3, 0 <= random.random() < 1)
l = list(range(10)); random.shuffle(l); print(sorted(l), l != sorted(l)); s = random.sample(l, 4); print(len(s), all(x in l for x in s), len({x: 1 for x in s}))
c = random.choices(["a", "b"], weights=[1, 0], k=5); print(c, len(random.choices("xyz", k=7)), random.choice([7]))
for f in (lambda: random.choice([]), lambda: random.sample([1], 2), lambda: random.randint(5, 1), lambda: random.randrange(0)):
    try: print(f())
    except (IndexError, ValueError) as e: print(type(e).__name__)
t0 = time.time(); m0 = time.monotonic(); time.sleep(0.05); d = time.monotonic() - m0; print(0.03 <= d < 0.09, time.time() > 1.7e9, time.time_ns() > 17 * 10 ** 17, time.perf_counter() >= 0)
print(pow(3, 200, 1000007), pow(2, 10, 1), pow(-3, 3, 7), pow(123456789, 987654321, 1000000007))
print(int(-0.5), round(-1.5), round(2.5), round(3.5), round(1e3), round(12.345, 1), round(-7, -1), round(15, -1), round(25, -1), round(1234.5, -2))
print(0.1 * 3, 1.1 + 2.2, 1e-320, 2 ** 0.5, 10 ** -3, 1e3 // 7, -1e3 // 7, 5 // 0.3, 5 % 0.3, 1 // 0.1, 1 % 0.1, -1 % 0.1, 1e18 // 1, 3.0 // 1, -0.5 // 1)
print(abs(-3), abs(-3.5), abs(True), -(-3), +5, not 3, 3 is not None, 5 // 2 * 2 + 5 % 2)
x = 10; x += 5; x -= 3; x *= 2; x //= 5; x **= 3; x %= 50; x |= 8; x &= 12; x ^= 5; x <<= 3; x >>= 1; x /= 4; print(x)
print(max(1, 2.5), max(2, 2.0), min(2.0, 2), max([1, 2], [1, 3]), max("a", "b", key=ord), max([3, -5, 4], key=abs))
print(0b1010 & 0xF, 0o17 ^ 5, ~5, -5 >> 1, -5 // 2, 1 << 10, 7 & -8, True & False, True | False, True ^ True, 5 & 3 == 1, (5 & 3) == 1)
print(bool("0"), bool(0.0), bool([0]), bool(None), not None, 1 and 2 and 3, 0 or "" or [] or "last", 1 if 0 else 2 if 0 else 3)
print(float("nan") == float("nan"), 1 == True, "1" == 1, None == 0, [] == (), 1.0 == 1, 2 in [1.0, 2.0], None in [None], 10 ** 2 == 100.0)
i = 0
while True:
    i += 1
    if i % 2: continue
    if i > 6: break
    print(i, end=",")
print()
for i in range(3):
    for j in range(3):
        if j == 1: break
    else:
        print("never")
    print(i, j, end=";")
print()
a = b = [1]; b.append(2); print(a, a is b); a, b = b, a; x = y = 0; x += 1; print(x, y)
print(*range(3), *"ab", sep="|"); print(*[]); print([*range(3), 9], (*"xy",), end="\n")
if (n := 5) > 3: print("walrus", n)
print("done")
)_",
    R"_(2024-02-29 15:04:05|29/02/24|Thursday Thu February Feb|03:04 PM|060|%|2024-02-29|15:04:05|15:04|02/29/24|02/29/24|15:04:05|Thu Feb 29 15:04:05 2024|29|4|4
2001 9 9 1 46 40 6 252 2001 1 252 01:46
(1970, 1, 1, 0, 0, 0, 3, 1, 0)
(1970, 1, 1, 23, 59, 59, 3, 1, 0)
(2000, 2, 29, 0, 0, 0, 1, 60, 0)
(2000, 3, 1, 0, 0, 0, 2, 61, 0)
(2100, 1, 1, 0, 0, 0, 4, 1, 0)
(2024, 2, 29, 0, 0, 0, 3, 60, 0)
deque([2, 3, 4], maxlen=3) [2, 3, 4] 3 2 4
deque([2], maxlen=3) 0 3 deque([2], maxlen=3)
deque([7, 8, 9], maxlen=3) 24 9 True
deque([], maxlen=3) deque(['a', 'b'])
pop from an empty deque
pop from an empty deque
2.5 0.2 1.5 2 2.5 1.5 2.138089935299395 0.7071067811865476
mean requires at least one data point
1.0 0.9999999999999999 1.0 1.0 0.0
6 5 2 1 2432902008176640000 True False False True False 0.881373587019543 1.3169578969248166 0.5493061443340549 0.5204998778130465 0.4795001221869534 1.0000050000166668e-05 9.99995000033333e-06
2 3.141592653589793 True
1 6 True
[0, 3, 6, 9]
[2, 6, 10]
True True
[0, 1, 2, 3, 4, 5, 6, 7, 8, 9] True
4 True 4
['a', 'a', 'a', 'a', 'a'] 7 7
IndexError
ValueError
ValueError
ValueError
True True True True
959082 0 1 652541198
0 -2 2 4 1000 12.3 -10 20 20 1200.0
0.30000000000000004 3.3000000000000003 1e-320 1.4142135623730951 0.001 142.0 -143.0 16.0 0.20000000000000018 9.0 0.09999999999999995 5.551115123125783e-17 1e+18 3.0 -1.0
3 3.5 1 3 5 False True 5
9.0
2.5 2 2.0 [1, 3] b -5
10 10 -6 -3 -3 1024 0 False True False True True
True False True False True 3 last 3
False True False False False True True True True
2,4,6,
0 1;1 1;2 1;
[1, 2] True
1 0
0|1|2|a|b

[0, 1, 2, 9] ('x', 'y')
walrus 5
done
)_"},
    // ---- ways of writing
    {"ways of writing", ckt::Language::Python, 32,
    R"_(# ways of writing
import threading, time
x = (1 +
     2 +  # a comment
     3)
y = 1 + \
    2
s = ("one "
     "two " 'three')
l = [
    1,
    2,

    3,
]
d = {
    "a": 1,  # first
    'b': [1,
          2],
}
print(x, y, s, l, d); z = 5; print(z);
if z: print("one line")
for i in range(3): print(i, end=" "); print("same line", end=" ")
print()
while z > 3: z -= 1
if z == 3: pass
elif z == 4: print("no")
else: print("no")
def f(x: int, y: float = 2.0, scale=1) -> float:
    """A text that explains."""
    return (x + y) * scale
def show(a, *args): return a, args
print(f(1), f(1, 3), f(1, y=5, scale=2), show(1, 2, 3), show(*[1]))
count: int = 5
name: str = "typed"
print(count, name)
def deco(fn):
    def inner(*a):
        print("before", end=" ")
        r = fn(*a)
        print("after", end=" ")
        return r
    return inner
@deco
def add(a, b): return a + b
print(add(1, 2))
def tag(t):
    def d(fn):
        return lambda *a: t + str(fn(*a))
    return d
@tag("<")
@deco
def two(): return 2
print(two())
def twice(fn): return lambda self, *a: fn(self, *a) * 2
class P(object):
    limit = 3
    names = ["a"]
    def __init__(self, v=0): self.v = v
    @twice
    def got(self, k=1): return self.v * k
    @tag("[")
    @twice
    def both(self): return self.v
    def plain(self): return self.v
    def __repr__(self): return f"P({self.v})"
def named(c): c.name = c.__name__.lower(); return c
@named
class Q(P):
    def got(self): return super().got(3) + 1
p, q = P(4), Q(5); print(p.got(), p.got(3), p.both(), p.plain(), q.got(), q.both(), Q.name, q.name, p, str(q), P.plain(p), P.plain.__name__, P.limit, q.limit, p.__class__ is P, isinstance(q, P))
setattr(p, "w", 7); print(p.w, getattr(p, "w"), hasattr(p, "u"))
for i, (a, b) in enumerate(zip([1, 2], "xy")): print(i, a, b, end="; ")
for a, *r in [(1, 2, 3), (4,)]: print(a, r, end="; ")
print()
it = iter([3, 2, 1])
while (v := next(it, None)) is not None: print(v, end=" ")
print()
n = 3.14159
print(f"{n!r:>10}|{'a' if n > 3 else 'b'}|{d['a']}|{n:>{z}.1f}|{'{'}|{n * 2 = :.2f}|{[c for c in 'ab']}|{ {'k': 1}['k'] }")
print("a" "b", 'x' + "y", r"\d", "\\d", "\u00b0C", "\t|", "%s %%" % 5, "nl\\n", '\'', "\"")
print(not 1 == 2, not (1 and 0), 1 if 0 else 2, (lambda a, b=2, *c: (a, b, c))(1, 2, 3), -2 ** 2, 2 ** -1, not True or True, 1 < 2 == True, (1 < 2) == True)
t = 1,; u = (); print(t, u, (1), (1,), [(1, 2)], len(((1, 2), 3)))
global_list = []
def worker(n, wait):
    for i in range(3):
        time.sleep(wait)
        global_list.append((n, i))
ts = [threading.Thread(target=worker, args=(k, 0.1 + 0.03 * k)) for k in range(2)]
for t in ts: t.start()
for t in ts: t.join()
print(global_list, ts[0].is_alive())
ev = threading.Event(); lock = threading.Lock()
def waiter():
    ev.wait()
    with lock: print("event", ev.is_set())
w = threading.Thread(target=waiter, daemon=True); w.start(); time.sleep(0.05); print("set"); ev.set(); w.join(); print(ev.wait(0.1), w.is_alive()); ev.clear(); print(ev.wait(0.05))
tm = threading.Timer(0.05, lambda: print("timer")); tm.start(); tm.join()
if __name__ == "__main__": print("main", __name__)
try: pass
except: print("no")
else: print("else")
finally: print("finally")
del l[0], d["a"]; print(l, d)
def g():
    """only a text"""
print(g(), g.__name__)
def h(a, b=[]): b.append(a); return b
print(h(1), h(2), h(3, []))
a = [1, 2, 3]; a[1], a[2] = a[2], a[1]; a[0] += 5; print(a); m = [[0] * 2] * 2; m[0][0] = 1; print(m); k = {}; k["x"] = k.get("x", 0) + 1; print(k)
print([i for i in range(3)], [j for i in range(3) for j in range(i)], [(i, j) for i in range(2) for j in "ab"], {i: j for i, j in [(1, 2)]}, [i if i % 2 else -i for i in range(4)], [[1, 2][k] for k in (0, 1)])
print(type(1).__name__, type("") is str, type([]) == list, type(1.0) == type(2.0), type(None).__name__, type(len).__name__, type(f).__name__)
)_",
    "6 3 one two three [1, 2, 3] {'a': 1, 'b': [1, 2]}\n"
    "5\n"
    "one line\n"
    "0 same line 1 same line 2 same line \n"
    "3.0 4 12 (1, (2, 3)) (1, ())\n"
    "5 typed\n"
    "before after 3\n"
    "before after <2\n"
    "8 24 [8 4 31 [10 q q P(4) P(5) 4 plain 3 3 True True\n"
    "7 7 False\n"
    "0 1 x; 1 2 y; 1 [2, 3]; 4 []; \n"
    "3 2 1 \n"
    "   3.14159|a|1|3.1|{|n * 2 = 6.28|['a', 'b']|1\n"
    "ab xy \\d \\d °C \011| 5 % nl\\n ' \"\n"
    "True True 2 (1, 2, (3,)) -4 0.5 True False True\n"
    "(1,) () 1 (1,) [(1, 2)] 2\n"
    "[(0, 0), (1, 0), (0, 1), (1, 1), (0, 2), (1, 2)] False\n"
    "set\n"
    "event True\n"
    "True False\n"
    "False\n"
    "timer\n"
    "main __main__\n"
    "else\n"
    "finally\n"
    "[2, 3] {'b': [1, 2]}\n"
    "None g\n"
    "[1, 2] [1, 2] [3]\n"
    "[6, 3, 2]\n"
    "[[1, 0], [1, 0]]\n"
    "{'x': 1}\n"
    "[0, 1, 2] [0, 0, 1] [(0, 'a'), (0, 'b'), (1, 'a'), (1, 'b')] {1: 2} [0, 1, -2, 3] [1, 2]\n"
    "int True True True NoneType builtin_function_or_method function\n"},
    // ---- texts of one's own classes
    {"texts of one's own classes", ckt::Language::Python, 32,
    R"_(# texts of one's own classes, everywhere where a text is made
class P:
    def __init__(self, x): self.x = x
    def __str__(self): return "P" + str(self.x)
    def __repr__(self): return "<P " + repr(self.x) + ">"
class Q:
    def __repr__(self): return "Q!"
class R(Exception):
    def __str__(self): return "my R"
p = P(3); q = Q()
print("{}".format(p), "{!r}".format(p), "%s" % p, "%r" % p, "%s and %s" % (p, q), f"{p}", f"{p!r}", f"{q}", str(p), repr(p), [p, q], (p,), {"a": p}, str([p]))
print("{0} {0}".format(p), "{a}".format(a=q), "{:>5}|".format("ab"), "{0:>{1}}|".format("ab", 6), "{:{w}.{d}f}|".format(3.14159, w=8, d=2), "{0[1]} {0[0]}".format([1, 2]), "{d[k]}".format(d={"k": 5}), "{0.x}".format(p))
print("%(a)s-%(b)03d" % {"a": 1, "b": 2}, "%5.1f%%" % 12.34, "%-6s|" % "ab", "%6s|" % "ab", "%.2s|" % "abc", "%*d|" % (5, 42), "%.3d" % 5, "%+d % d" % (3, 4), "%#x %#o" % (255, 8), "%c%c" % ("a", 66), "%e" % 12345.678, "%g %g" % (1e10, 0.0001), "%i" % 3.99, "%x" % 255, "%%")
for f, v in (("%d", "x"), ("%x", 1.5), ("%f", "x"), ("%d %d", 1), ("%d", (1, 2)), ("%y", 1), ("%c", "ab"), ("%", 1), ("%(a)s", 5)):
    try: print(f % v)
    except Exception as e: print(type(e).__name__, "-", e)
for v, f in ((5, ".2"), (5, "s"), ("a", "d"), (1.5, "d"), (1.5, "x"), (5, ",s"), ("a", "=5"), (5, "5.5d"), (5, "+c"), (1.5, "%%"), (5, "zz"), ("abc", "+"), (5, ",b"), (3.0, "."), (True, "d"), (True, ""), (None, "5"), ([1], "5"), (300, "c"), (5, ",_d")):
    try: print("[" + format(v, f) + "]")
    except Exception as e: print(type(e).__name__, "-", e)
print(format(1234567, ",d"), format(1234567, "_d"), format(1234567.891, ",.2f"), format(1234567.891, "_.1f"), format(0xFFFFFF, "_x"), format(255, "#_b"), format(-1234, "08,d"), format(1234, "010,"), format(7, "020,.10F"), format(1234.5, "012,.1f"))
print(format(5.0, ".3"), format(1000000.0, ".10"), format(100.0, ".3"), format(123456.789, ".3"), format(1e-5, ".2"), format(0.0, ".1"), format(12.0, ".0"), format(1.5, "n"), format(1500, "n"), format(3.0, "#.0f"), format(3.0, "#g"), format(255, "#X"))
print(format("ab", "05"), format("ab", "*^7"), format("ab", "·>5"), format(3, "·^5"), "ab".center(6, "·"), "ab".ljust(5, "·") + "|", "ab".rjust(5, "·"), format("abc", ".2"), format("abc", "5.1") + "|", format(-5, "=+06"), format(-5, "x^6"), format(5, "<05") + "|", format(-2.5, "*=8"))
print(format(float("inf"), "08.2f"), format(float("nan"), "F"), format(float("-inf"), "E"), format(-0.0, ".0f"), format(1e300, ".3e"), format(0.5, ".0%"), format(0.125, "%"), format(0.1234, ".1%"), format(12345.6789, "G"), format(1e20, "G"), format(True, "5"), format(2**40, ",x") if False else "-")
try: print("{} {}".format(1))
except Exception as e: print(type(e).__name__, "-", e)
try: print("{x}".format(1))
except Exception as e: print(type(e).__name__, "-", e)
try: print("{".format(1))
except Exception as e: print(type(e).__name__, "-", e)
try: print("}".format(1))
except Exception as e: print(type(e).__name__, "-", e)
try: print("{} {0}".format(1))
except Exception as e: print(type(e).__name__, "-", e)
try: raise R("x")
except R as e: print("%s" % e, "{}".format(e), f"{e}", str(e), repr(e), e)
print("a{{b}}c{}".format(1), "{:d}".format(True), "{!s:>5}".format(7), "{:,}".format(1234567), "{:08.3f}".format(-3.14159), "{:+}".format(5), "{:x}".format(255), "{:%}".format(0.5), "{:e}".format(1234.5))
)_",
    R"_(P3 <P 3> P3 <P 3> P3 and Q! P3 <P 3> Q! P3 <P 3> [<P 3>, Q!] (<P 3>,) {'a': <P 3>} [<P 3>]
P3 P3 Q!    ab|     ab|     3.14| 2 1 5 3
1-002  12.3% ab    |     ab| ab|    42| 005 +3  4 0xff 0o10 aB 1.234568e+04 1e+10 0.0001 3 ff %%
TypeError - %d format: a real number is required, not str
TypeError - %x format: an integer is required, not float
TypeError - must be real number, not str
TypeError - not enough arguments for format string
TypeError - not all arguments converted during string formatting
ValueError - unsupported format character 'y' (0x79) at index 1
TypeError - %c requires int or char
ValueError - incomplete format
TypeError - format requires a mapping
ValueError - Precision not allowed in integer format specifier
ValueError - Unknown format code 's' for object of type 'int'
ValueError - Unknown format code 'd' for object of type 'str'
ValueError - Unknown format code 'd' for object of type 'float'
ValueError - Unknown format code 'x' for object of type 'float'
ValueError - Cannot specify ',' with 's'.
ValueError - '=' alignment not allowed in string format specifier
ValueError - Precision not allowed in integer format specifier
ValueError - Sign not allowed with integer format specifier 'c'
ValueError - Invalid format specifier '%%' for object of type 'float'
ValueError - Unknown format code 'z' for object of type 'int'
ValueError - Sign not allowed in string format specifier
ValueError - Cannot specify ',' with 'b'.
ValueError - Format specifier missing precision
[1]
[True]
TypeError - unsupported format string passed to NoneType.__format__
TypeError - unsupported format string passed to list.__format__
[Ĭ]
ValueError - Cannot specify both ',' and '_'.
1,234,567 1_234_567 1,234,567.89 1_234_567.9 ff_ffff 0b1111_1111 -001,234 00,001,234 0,000,007.0000000000 00,001,234.5
5.0 1000000.0 1e+02 1.23e+05 1e-05 0e+00 1e+01 1.5 1500 3. 3.00000 0XFF
ab000 **ab*** ···ab ··3·· ··ab·· ab···| ···ab ab a    | -00005 xx-5xx 50000| -****2.5
00000inf NAN -INF -0 1.000e+300 50% 12.500000% 12.3% 12345.7 1E+20     1 -
IndexError - Replacement index 1 out of range for positional args tuple
KeyError - 'x'
ValueError - Single '{' encountered in format string
ValueError - Single '}' encountered in format string
ValueError - cannot switch from automatic field numbering to manual field specification
my R my R my R my R R('x') my R
a{b}c1 1     7 1,234,567 -003.142 +5 ff 50.000000% 1.234500e+03
)_"},
    // ---- words of objects, lists that hold themselves
    {"words of objects, lists that hold themselves", ckt::Language::Python, 32,
    R"_(for v, s in ((5, 'z'), (5, 'zd'), ('a', 'z'), (-0.001, 'z.1f'), (-0.0, 'z'), (-0.04, '+z.1f'), (-0.0, 'z.2g'), (-1e-9, 'z.3e'), (True, 'z'), (-0.0001, 'z.1%'), (-0.0, 'z010'), (5, 'zz')):
    try:
        print(repr(v), s, repr(format(v, s)))
    except Exception as e:
        print(repr(v), s, type(e).__name__, e)
for n in (0, 5, 15, 25, 35, -15, -25, 149, 150, 151, 250, 1234567890123456789, -1234567890123456789, 5000000000000000000, 4999999999999999999):
    print(n, [round(n, -k) for k in range(0, 21)])
import math
for x in (float('nan'), float('inf'), -float('inf'), 2.5, 3.5, -2.5, -0.5):
    for f in (round, int, math.floor, math.ceil, math.trunc):
        try:
            print(f(x), end=' ')
        except Exception as e:
            print(type(e).__name__, e, end=' | ')
    print()
class P:
    def __init__(self, n): self.n = n
    def __repr__(self): return "P(%d)" % self.n
class Q(P):
    def __str__(self): return "q" + str(self.n)
p, q = P(1), Q(2)
print(p, q, [p, q], (q,), {"a": q, 3: [p]}, repr(q), str(q), f"{q} {q!r} {q!s:>5} {[q]}", "%s %r" % (q, q), "{} {!r}".format(q, q))
l = [1, 2]
l.append(l)
d = {"x": l}
d["d"] = d
print(l, d, [q, l], str(d), repr(l))
l2 = [q]
l2.append(l2)
print(l2, "%s" % l2)
class Bad:
    def __repr__(self): raise ValueError("no words")
for f in (lambda: print(Bad()), lambda: str([Bad()]), lambda: "%s" % Bad(), lambda: f"{Bad()}", lambda: "{}".format([Bad()]), lambda: repr({1: Bad()})):
    try:
        f()
    except ValueError as e:
        print("caught", e, repr(e), [e])
class Off(Exception): pass
try:
    raise Off("a", 2)
except Off as e:
    print(e, repr(e), e.args)
try:
    raise Off
except Off as e:
    print("[" + str(e) + "]", repr(e), e.args)
for e in (ValueError(p), ValueError(p, q), KeyError(q), KeyError("a"), ValueError(ValueError(q)), ValueError([q, "x"]), Off(p)):
    print(str(e), "|", repr(e), "|", [e], "|", "%s %r" % (e, e), f"{e} {e!r}")
from collections import deque
print(deque([1, q], maxlen=3), deque([1, 2], maxlen=3), deque([q]), [deque([1])])
class T(Exception):
    def __str__(self): return "own words"
try:
    raise T(5)
except T as e:
    print(e, repr(e), "%s" % e, [e])
x = [1]
for i in range(40): x = [x]
print(x)
)_",
    R"_(5 z ValueError Negative zero coercion (z) not allowed in integer format specifier
5 zd ValueError Negative zero coercion (z) not allowed in integer format specifier
'a' z ValueError Negative zero coercion (z) not allowed in string format specifier
-0.001 z.1f '0.0'
-0.0 z '0.0'
-0.04 +z.1f '+0.0'
-0.0 z.2g '0'
-1e-09 z.3e '-1.000e-09'
True z ValueError Negative zero coercion (z) not allowed in integer format specifier
-0.0001 z.1% '0.0%'
-0.0 z010 '00000000.0'
5 zz ValueError Unknown format code 'z' for object of type 'int'
0 [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
5 [5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
15 [15, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
25 [25, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
35 [35, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
-15 [-15, -20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
-25 [-25, -20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
149 [149, 150, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
150 [150, 150, 200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
151 [151, 150, 200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
250 [250, 250, 200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
1234567890123456789 [1234567890123456789, 1234567890123456790, 1234567890123456800, 1234567890123457000, 1234567890123460000, 1234567890123500000, 1234567890123000000, 1234567890120000000, 1234567890100000000, 1234567890000000000, 1234567890000000000, 1234567900000000000, 1234568000000000000, 1234570000000000000, 1234600000000000000, 1235000000000000000, 1230000000000000000, 1200000000000000000, 1000000000000000000, 0, 0]
-1234567890123456789 [-1234567890123456789, -1234567890123456790, -1234567890123456800, -1234567890123457000, -1234567890123460000, -1234567890123500000, -1234567890123000000, -1234567890120000000, -1234567890100000000, -1234567890000000000, -1234567890000000000, -1234567900000000000, -1234568000000000000, -1234570000000000000, -1234600000000000000, -1235000000000000000, -1230000000000000000, -1200000000000000000, -1000000000000000000, 0, 0]
5000000000000000000 [5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 0, 0]
4999999999999999999 [4999999999999999999, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 5000000000000000000, 0, 0]
ValueError cannot convert float NaN to integer | ValueError cannot convert float NaN to integer | ValueError cannot convert float NaN to integer | ValueError cannot convert float NaN to integer | ValueError cannot convert float NaN to integer | 
OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | 
OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | OverflowError cannot convert float infinity to integer | 
2 2 2 3 2 
4 3 3 4 3 
-2 -2 -3 -2 -2 
0 0 -1 0 0 
P(1) q2 [P(1), P(2)] (P(2),) {'a': P(2), 3: [P(1)]} P(2) q2 q2 P(2)    q2 [P(2)] q2 P(2) q2 P(2)
[1, 2, [...]] {'x': [1, 2, [...]], 'd': {...}} [P(2), [1, 2, [...]]] {'x': [1, 2, [...]], 'd': {...}} [1, 2, [...]]
[P(2), [...]] [P(2), [...]]
caught no words ValueError('no words') [ValueError('no words')]
caught no words ValueError('no words') [ValueError('no words')]
caught no words ValueError('no words') [ValueError('no words')]
caught no words ValueError('no words') [ValueError('no words')]
caught no words ValueError('no words') [ValueError('no words')]
caught no words ValueError('no words') [ValueError('no words')]
('a', 2) Off('a', 2) ('a', 2)
[] Off() ()
P(1) | ValueError(P(1)) | [ValueError(P(1))] | P(1) ValueError(P(1)) P(1) ValueError(P(1))
(P(1), P(2)) | ValueError(P(1), P(2)) | [ValueError(P(1), P(2))] | (P(1), P(2)) ValueError(P(1), P(2)) (P(1), P(2)) ValueError(P(1), P(2))
P(2) | KeyError(P(2)) | [KeyError(P(2))] | P(2) KeyError(P(2)) P(2) KeyError(P(2))
'a' | KeyError('a') | [KeyError('a')] | 'a' KeyError('a') 'a' KeyError('a')
q2 | ValueError(ValueError(P(2))) | [ValueError(ValueError(P(2)))] | q2 ValueError(ValueError(P(2))) q2 ValueError(ValueError(P(2)))
[P(2), 'x'] | ValueError([P(2), 'x']) | [ValueError([P(2), 'x'])] | [P(2), 'x'] ValueError([P(2), 'x']) [P(2), 'x'] ValueError([P(2), 'x'])
P(1) | Off(P(1)) | [Off(P(1))] | P(1) Off(P(1)) P(1) Off(P(1))
deque([1, P(2)], maxlen=3) deque([1, 2], maxlen=3) deque([P(2)]) [deque([1])]
own words T(5) own words [T(5)]
[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]
)_"},
    // ---- ljust, center, zfill
    {"ljust, center, zfill", ckt::Language::Python, 32,
    R"_(for s in ("", "a", "ab", "abc", "-5", "+7", "-", "äö", "12345"):
    for w in (-3, 0, 1, 2, 3, 4, 5, 6, 9):
        print(s.ljust(w, "*") + "|" + s.rjust(w, "é") + "|" + s.center(w, ".") + "|" + s.zfill(w) + "|" + s.center(w), end=" ")
    print()
print(len("x".ljust(1000)), len("x".center(1001)), len("-1".zfill(5000)), len("äö".rjust(700, "ß")))
for f in (lambda: "a".ljust(5, "ab"), lambda: "a".center(5, "")):
    try:
        f()
    except TypeError as e:
        print(e)
)_",
    R"_(|||| |||| *|é|.|0|  **|éé|..|00|   ***|ééé|...|000|    ****|éééé|....|0000|     *****|ééééé|.....|00000|      ******|éééééé|......|000000|       *********|ééééééééé|.........|000000000|          
a|a|a|a|a a|a|a|a|a a|a|a|a|a a*|éa|a.|0a|a  a**|ééa|.a.|00a| a  a***|éééa|.a..|000a| a   a****|ééééa|..a..|0000a|  a   a*****|éééééa|..a...|00000a|  a    a********|ééééééééa|....a....|00000000a|    a     
ab|ab|ab|ab|ab ab|ab|ab|ab|ab ab|ab|ab|ab|ab ab|ab|ab|ab|ab ab*|éab|.ab|0ab| ab ab**|ééab|.ab.|00ab| ab  ab***|éééab|..ab.|000ab|  ab  ab****|ééééab|..ab..|0000ab|  ab   ab*******|éééééééab|....ab...|0000000ab|    ab    
abc|abc|abc|abc|abc abc|abc|abc|abc|abc abc|abc|abc|abc|abc abc|abc|abc|abc|abc abc|abc|abc|abc|abc abc*|éabc|abc.|0abc|abc  abc**|ééabc|.abc.|00abc| abc  abc***|éééabc|.abc..|000abc| abc   abc******|ééééééabc|...abc...|000000abc|   abc    
-5|-5|-5|-5|-5 -5|-5|-5|-5|-5 -5|-5|-5|-5|-5 -5|-5|-5|-5|-5 -5*|é-5|.-5|-05| -5 -5**|éé-5|.-5.|-005| -5  -5***|ééé-5|..-5.|-0005|  -5  -5****|éééé-5|..-5..|-00005|  -5   -5*******|ééééééé-5|....-5...|-00000005|    -5    
+7|+7|+7|+7|+7 +7|+7|+7|+7|+7 +7|+7|+7|+7|+7 +7|+7|+7|+7|+7 +7*|é+7|.+7|+07| +7 +7**|éé+7|.+7.|+007| +7  +7***|ééé+7|..+7.|+0007|  +7  +7****|éééé+7|..+7..|+00007|  +7   +7*******|ééééééé+7|....+7...|+00000007|    +7    
-|-|-|-|- -|-|-|-|- -|-|-|-|- -*|é-|-.|-0|-  -**|éé-|.-.|-00| -  -***|ééé-|.-..|-000| -   -****|éééé-|..-..|-0000|  -   -*****|ééééé-|..-...|-00000|  -    -********|éééééééé-|....-....|-00000000|    -     
äö|äö|äö|äö|äö äö|äö|äö|äö|äö äö|äö|äö|äö|äö äö|äö|äö|äö|äö äö*|éäö|.äö|0äö| äö äö**|ééäö|.äö.|00äö| äö  äö***|éééäö|..äö.|000äö|  äö  äö****|ééééäö|..äö..|0000äö|  äö   äö*******|éééééééäö|....äö...|0000000äö|    äö    
12345|12345|12345|12345|12345 12345|12345|12345|12345|12345 12345|12345|12345|12345|12345 12345|12345|12345|12345|12345 12345|12345|12345|12345|12345 12345|12345|12345|12345|12345 12345|12345|12345|12345|12345 12345*|é12345|12345.|012345|12345  12345****|éééé12345|..12345..|000012345|  12345   
1000 1001 5000 700
The fill character must be exactly one character long
The fill character must be exactly one character long
)_"},
    // ---- searching in texts
    {"searching in texts", ckt::Language::Python, 32,
    R"_(s = "Größe: 5 µm – ok, größer"
for t in ("ö", "µ", "ok", "r", "", "xyz", "größer", "G"):
    print(repr(t), s.find(t), s.rfind(t), s.find(t, 4), s.rfind(t, 4), s.find(t, 4, 12), s.rfind(t, 4, 12), s.find(t, -5), s.rfind(t, -5, -1), s.find(t, 100), s.rfind(t, 100), s.find(t, 6, 3))
a = "abcabcabc"
for t in ("abc", "c", "", "ca", "abcabcabcabc"):
    print(repr(t), a.find(t), a.rfind(t), a.find(t, 1), a.rfind(t, 0, -1), a.find(t, 9), a.find(t, 10), a.rfind(t, 9), a.find(t, 3, 5), a.index("b", 2), a.rindex("b"))
try:
    a.index("x")
except ValueError as e:
    print(e)
try:
    a.rindex("abc", 7)
except ValueError as e:
    print(e)
print("°C 25 µ°C".strip("°C"), "°C 25 µ°C".rstrip("C°"), "°C 25 µ°C".lstrip("C°"), repr("  x y\t\n".strip()), "aaa".strip("a") == "", "ö".zfill(4), "-5".zfill(5), "+ö".zfill(4), "12345".zfill(3))
print("a\r\nb\nc\rd\n\ne".splitlines(), "".splitlines(), "\n".splitlines(), "x\r\n".splitlines(), "\r\n\r\nz".splitlines())
print("ab,c,,d".split(","), "a  b ".split(), "a b c".split(" ", 1), "ö–ü".split("–"), "x".join(["1", "ö"]))
)_",
    R"_('ö' 2 20 20 20 -1 -1 20 20 -1 -1 -1
'µ' 9 9 9 9 9 9 -1 -1 -1 -1 -1
'ok' 14 14 14 14 -1 -1 -1 -1 -1 -1 -1
'r' 1 23 19 23 -1 -1 19 19 -1 -1 -1
'' 0 24 4 24 4 12 19 23 -1 -1 -1
'xyz' -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1
'größer' 18 18 18 18 -1 -1 -1 -1 -1 -1 -1
'G' 0 0 -1 -1 -1 -1 -1 -1 -1 -1 -1
'abc' 0 6 3 3 -1 -1 -1 -1 4 7
'c' 2 8 2 5 -1 -1 -1 -1 4 7
'' 0 9 1 8 9 -1 9 3 4 7
'ca' 2 5 2 5 -1 -1 -1 -1 4 7
'abcabcabcabc' -1 -1 -1 -1 -1 -1 -1 -1 4 7
substring not found
substring not found
 25 µ °C 25 µ  25 µ°C 'x y' True 000ö -0005 +00ö 12345
['a', 'b', 'c', 'd', '', 'e'] [] [''] ['x'] ['', '', 'z']
['ab', 'c', '', 'd'] ['a', 'b'] ['a', 'b c'] ['ö', 'ü'] 1xö
)_"},
    // ---- keys, and lists that get too long
    {"keys, and lists that get too long", ckt::Language::Python, 32,
    R"_(import random
from statistics import median
d = {1: "a", 1.0: "b", True: "c", 0.0: "z", -0.0: "y", "1": "s"}
print(d, len(d), 2.0 in d, d[1.0], d[False])
for i in range(20):
    d[i * 7 % 23] = i
print(d)
del d[7]
del d["1"]
d[7] = "again"
print(d.pop(14), d.pop(99, None), list(d.items())[-2:], len(d), 21 in d, 22 in d)
e = {}
for i in range(300):
    e[(i % 17, str(i % 19))] = i
print(len(e), e[(15, "5")], (16, "18") in e, (17, "0") in e)
for i in range(0, 300, 3):
    e.pop((i % 17, str(i % 19)))
print(len(e), sum(e.values()), list(e)[:3], list(e)[-1])
f = {}
for k in reversed(list(e)):
    f[k] = e[k]
print(e == f, list(e) == list(f))
f.update({(0, "x"): 1})
print(e == f, len(f), f.get((0, "x")), f.get("no", 5))
while len(f) > 10:
    del f[list(f)[len(f) // 2]]
print(f)
for bad in ([1], {}, (1, [2])):
    try:
        f[bad] = 2
    except TypeError as x:
        print(x)
try:
    print(f["no"])
except KeyError as x:
    print("KeyError", x)
s = "Größe: 5 µm – ok"
print(len(s), s[2:5], s[-2:], s[::-1], s.replace("ö", "oe"), s.find("µ"), s[9], s.split(" "), "µm" in s, s[3:-3:3])
t = "ab" * 5
print(t.replace("ab", "b"), t.replace("a", ""), t.replace("ab", "-", 2), t.count("ab"), t.rfind("a"), t.find("ba", 4), t.split("b"), "aa" in t)
print(0 <= random.choice(range(10 ** 12)) < 10 ** 12, random.choice([5]), random.choice("x"), median([3, 1, 2]), median([4, 1, 3, 2]))
full = []
try:
    while True:
        full.append("x" * 1000)
except MemoryError:
    full = []
    print("full")
print(sum([1] * 1000), len(full))
)_",
    R"_({1: 'c', 0.0: 'y', '1': 's'} 3 False c y
{1: 10, 0.0: 0, '1': 's', 7: 1, 14: 2, 21: 3, 5: 4, 12: 5, 19: 6, 3: 7, 10: 8, 17: 9, 8: 11, 15: 12, 22: 13, 6: 14, 13: 15, 20: 16, 4: 17, 11: 18, 18: 19}
2 None [(18, 19), (7, 'again')] 19 True True
300 100 False False
200 30000 [(1, '1'), (2, '2'), (4, '4')] (10, '14')
True False
False 201 1 5
{(10, '14'): 299, (9, '13'): 298, (7, '11'): 296, (6, '10'): 295, (4, '8'): 293, (5, '5'): 5, (4, '4'): 4, (2, '2'): 2, (1, '1'): 1, (0, 'x'): 1}
unhashable type: 'list'
unhashable type: 'dict'
unhashable type: 'list'
KeyError 'no'
16 öße ok ko – mµ 5 :eßörG Groeße: 5 µm – ok 9 µ ['Größe:', '5', 'µm', '–', 'ok'] True ß µ–
bbbbb bbbbb --ababab 5 8 5 ['a', 'a', 'a', 'a', 'a', ''] False
True 5 x 2 2.5
full
1000 0
)_"},
    // ---- random formats
    {"random formats", ckt::Language::Python, 32,
    R"_(try: print(format(1e+22, '_^8.6X'))
except Exception as e: print(type(e).__name__)
try: print(round(65535))
except Exception as e: print(type(e).__name__)
try: print(round(-5.398728749625701e-09, 1))
except Exception as e: print(type(e).__name__)
try: print(format(-1000000000, '0_.2'))
except Exception as e: print(type(e).__name__)
try: print(format(0.0, '0>1.10f'))
except Exception as e: print(type(e).__name__)
try: print(format(42, '8_.2d'))
except Exception as e: print(type(e).__name__)
try: print(format(-0.0, '_^+20,.1%'))
except Exception as e: print(type(e).__name__)
try: print((5481780775902.643 + -1))
except Exception as e: print(type(e).__name__)
try: print(format(5e-324, '*<020.10e'))
except Exception as e: print(type(e).__name__)
try: print("%+010.0d" % (0.6666666666666666,))
except Exception as e: print(type(e).__name__)
try: print(format(3347095062590.1816, '<+08.6d'))
except Exception as e: print(type(e).__name__)
try: print(format(0.5, '^1.1f'))
except Exception as e: print(type(e).__name__)
try: print("%6g" % (-1,))
except Exception as e: print(type(e).__name__)
try: print(format(889694.4742752251, ' 01_.0e'))
except Exception as e: print(type(e).__name__)
try: print(round(-1000000000, 2))
except Exception as e: print(type(e).__name__)
try: print((-0.04960739672652062 * 65535))
except Exception as e: print(type(e).__name__)
try: print((656.142 + -300))
except Exception as e: print(type(e).__name__)
try: print(float(repr(0.1)))
except Exception as e: print(type(e).__name__)
try: print(format(1, '*<12.0G'))
except Exception as e: print(type(e).__name__)
try: print((698.0 * 76.501835))
except Exception as e: print(type(e).__name__)
try: print(format(-0.0004150059640368786, '^05.6x'))
except Exception as e: print(type(e).__name__)
try: print(format(42.11799054143914, '05,.3f'))
except Exception as e: print(type(e).__name__)
try: print(format(-0.0038090897269419167, '=-05,.3F'))
except Exception as e: print(type(e).__name__)
try: print(format(7, '^_.2E'))
except Exception as e: print(type(e).__name__)
try: print(format(535000.3643322936, '0>12.3F'))
except Exception as e: print(type(e).__name__)
try: print(round(0.6666666666666666, 1))
except Exception as e: print(type(e).__name__)
try: print(round(-777.0, 7))
except Exception as e: print(type(e).__name__)
try: print(format(961.0, '<-20_.1x'))
except Exception as e: print(type(e).__name__)
try: print(format(7, '<5.2G'))
except Exception as e: print(type(e).__name__)
try: print(divmod(-300, 0.6666666666666666))
except Exception as e: print(type(e).__name__)
try: print(str(0.5))
except Exception as e: print(type(e).__name__)
try: print(format(123456789, '^+5.2o'))
except Exception as e: print(type(e).__name__)
try: print((32.8 % -1819.2891488219298))
except Exception as e: print(type(e).__name__)
try: print(format(3.14159, '^+,.10X'))
except Exception as e: print(type(e).__name__)
try: print((697.0 < 682.9900324))
except Exception as e: print(type(e).__name__)
try: print(format(-300, '= 12.0g'))
except Exception as e: print(type(e).__name__)
try: print(round(-940.9))
except Exception as e: print(type(e).__name__)
try: print(int(314.923))
except Exception as e: print(type(e).__name__)
try: print((-0.04624222308110642 == 42))
except Exception as e: print(type(e).__name__)
try: print((-1000000000 - 671.9555867890767))
except Exception as e: print(type(e).__name__)
)_",
    R"_(ValueError
65535
-0.0
ValueError
0.0000000000
ValueError
_______-0.0%________
5481780775901.643
4.9406564584e-324***
+000000000
ValueError
0.5
    -1
 9e+05
-1000000000
-3251.020744472529
356.14200000000005
0.1
1***********
53398.28083
ValueError
42.118
-0.004
7.00E+00
00535000.364
0.7
-777.0
ValueError
7    
(-451.0, 0.66666666666665)
0.5
ValueError
-1786.4891488219298
ValueError
False
-      3e+02
-941
314
False
-1000000671.9555868
)_"},
    // ---- random numbers of 32 bits
    {"random numbers of 32 bits", ckt::Language::MicroPython, 32,
    R"_(v0 = (((10000000000.0 * 75.4326) - (84.5 ** 0.001)) - ((1000000.0 * 96.44) - (16.514 * 64.4)))
print("%.3f" % v0)
v1 = ((v0 / 10) * (2.6017 + v0))
print(v1 < 3.3, [v1])
v2 = ((v1 / 10) % (97.84097 + v1))
print(v2)
v3 = (v2 // ((v0 % v1) - 1000))
print(v3)
v4 = ((78.674 % v3) / (3.3 - v0))
print(v4 < 66.5, [v4])
v5 = (((3.3 / v4) + (0 + 35.363)) % ((v4 - 0.001) * (0.1 * v4)))
print(v5)
v6 = v5
print(v6)
v7 = (((v2 + 71.56) % (v0 // 35.0)) + ((v3 + v6) * (v3 + v3)))
print(v7)
v8 = 7
print(f"{v8} {v8:.2f}")
v0 = ((25.69875 // 43.3) + (v4 + v1))
print(v0)
v1 = (76.305 - v8)
print(v1)
v2 = (10 % 24.212)
print(f"{v2} {v2:.2f}")
v3 = (((v3 + 72.7) // (v7 + v1)) * ((v3 / 0.001) / (v1 + v8)))
print(v3 < v3, [v3])
v4 = ((4095 // v1) + (1.5 - 7))
print(f"{v4} {v4:.2f}")
v5 = (((6.2727 - 7) + (5.0 ** v6)) // ((v4 - 3.3) / (72.09746 / v5)))
print(v5)
v6 = (((v2 * v6) - (v3 + v2)) + ((v1 * v3) * (v7 / v6)))
print(v6)
v7 = ((31.3365 + v7) % (88.3559 / v8))
print("%.3f" % v7)
v8 = ((7 + v3) / (v2 - v3))
print(v8)
v0 = 39.84
print(v0)
v1 = (v8 + v2)
print(v1)
v2 = ((123456 // v7) + (69.363 * 16777217))
print(v2)
v3 = 1e-06
print(v3)
v4 = (v8 / v1)
print(f"{v4} {v4:.2f}")
v5 = v2
print(v5)
v6 = ((29.0471 / v4) ** (v4 // 81.78))
print(v6)
v7 = 123456
print(v7)
v8 = 0.5
print(v8)
v0 = v6
print(v0)
v1 = (((73.89796 % v1) / (3.14159265 / 29.33)) ** ((v0 - 89.474) / (4095 // v6)))
print(f"{v1} {v1:.2f}")
v2 = ((73.3 // 49.45734) - v8)
print(v2 < v7, [v2])
v3 = (v1 / 87.08106)
print(f"{v3} {v3:.2f}")
v4 = (v5 / ((v3 + v8) * v2))
print(v4)
v5 = ((0.25 * v6) / (v7 + 123456))
print(v5)
v6 = (v4 + 39.006)
print(v6)
v7 = (((v4 + 1.0648) * (v2 % v6)) * ((v7 * v3) / (v3 + v4)))
print(v7)
v8 = ((v3 + v6) // (v5 / 3.3))
print(f"{v8} {v8:.2f}")
v0 = (v6 // v7)
print(v0 < 5.5831, [v0])
v1 = (3.14159265 - 1000)
print(v1)
v2 = (v7 - v5)
print(f"{v2} {v2:.2f}")
v3 = (((16777217 + 1000) - (100 + v2)) / ((v5 - 3) / 1.5))
print(v3)
)_",
    R"_(754229575680.000
False [5.6886223e+22]
5.688622e+21
7542295600.0
True [-1.0431042e-10]
9.468936e-15
9.468936e-15
1.1377244e+20
7 7.00
5.6886223e+22
69.305
10.0 10.00
False [0.0]
53.5 53.50
41361848000000.0
-10.0
0.612
0.7
39.84
10.7
1163919900.0
1e-06
0.06542056 0.07
1163919900.0
1.0
123456
0.5
1.0
0.90723896 0.91
True [0.5]
0.010418327 0.01
4560651000.0
1.0125065e-06
4560651000.0
643.1025
1.4864248e+16 14864248303779840.00
False [7091639.0]
-996.8584
643.1025 643.10
-8388739.0
)_"},
    // ---- functions, loops, arrays
    {"functions, loops, arrays", ckt::Language::Arduino, 32,
    R"_(// functions, loops, arrays, switch, scopes
const int N = 5;
#define TWICE(x) ((x) * 2)
#define LIMIT 100
int counts[N] = {3, 1, 4, 1, 5};
float table[] = {0.5, 1.5, 2.5};
int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
const char* names[] = {"zero", "one", "two"};
enum Mode { IDLE, RUN = 5, STOP };
Mode mode = IDLE;
int total = 0;
int later(int x);
int fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); }
int gcdOf(int a, int b) { while (b != 0) { int t = a % b; a = b; b = t; } return a; }
void add(int n) { total += n; }
int next() { static int n = 10; n += 2; return n; }
float mean(int k) { float s = 0; for (int i = 0; i < k; i++) s += counts[i]; return s / k; }
bool prime(int n) { if (n < 2) return false; for (int i = 2; i * i <= n; ++i) if (n % i == 0) return false; return true; }
long power(long b, int e) { long r = 1; while (e--) r *= b; return r; }
String line(int n, char c) { String s = ""; for (int i = 0; i < n; i++) s += c; return s; }
void setup() {
  Serial.begin(115200);
  Serial.println(fact(10)); Serial.println(gcdOf(48, 36)); add(3); add(4); Serial.println(total);
  Serial.println(next()); Serial.println(next()); Serial.println(next()); Serial.println(mean(N), 4); Serial.println(later(4)); Serial.println(power(3, 12));
  for (int i = 0; i < 30; i++) if (prime(i)) { Serial.print(i); Serial.print(' '); } Serial.println();
  for (int i = 0, j = 10; i < j; i += 2, j--) { Serial.print(i * j); Serial.print(","); } Serial.println();
  int i = 0; while (true) { i++; if (i == 3) continue; if (i > 6) break; Serial.print(i); } Serial.println();
  do { i--; } while (i > 2); Serial.println(i);
  for (int k = 0; k < 8; k++) {
    switch (k) {
      case 0: Serial.print("zero "); break;
      case 1: case 2: Serial.print("few "); break;
      case 3: Serial.print("three-");
      case 4: Serial.print("four "); break;
      case RUN: Serial.print("run "); break;
      default: Serial.print("many ");
    }
  }
  Serial.println();
  int x = 1; { int x = 2; x++; Serial.print(x); } Serial.println(x);
  for (int a = 0; a < 2; a++) for (int b = 0; b < 3; b++) { grid[a][b] *= a + 1; Serial.print(grid[a][b]); Serial.print(b < 2 ? " " : "\n"); }
  counts[2]++; counts[0] += counts[4]; counts[1] = counts[2]-- - 1; for (int k = 0; k < N; k++) { Serial.print(counts[k]); Serial.print(" "); } Serial.println();
  mode = STOP; Serial.println(mode); if (mode == STOP) Serial.println("stopped"); mode = RUN; Serial.println(mode == RUN ? "runs" : "no");
  Serial.println(TWICE(3 + 4)); Serial.println(LIMIT / 7); Serial.println(names[2]); Serial.println(sizeof(counts) / sizeof(counts[0])); Serial.println(sizeof(grid));
  Serial.println(line(5, '*')); Serial.println(table[1] * 3); Serial.println(1 / 3.0, 5); Serial.println(10 / 4); Serial.println(10 / 4.0); Serial.println(7 % 3); Serial.println(-7 / 2); Serial.println(-7 % 3);
  int y = 5; y = y++ + 1; Serial.println(y); y = 5; int z = y-- - --y; Serial.println(y); y ^= 0xF; Serial.println(y); y <<= 3; Serial.println(y); y >>= 2; Serial.println(y); y %= 7; Serial.println(y); y |= 8; y &= ~1; Serial.println(y);
  Serial.println(5 > 3 && 2 > 1); Serial.println(!(5 > 3) || 0); Serial.println(true + true); Serial.println(3 == 3 ? 'y' : 'n'); Serial.println('a' + 1); Serial.println((char)('a' + 1)); char c = 'x'; c++; Serial.println(c); Serial.println(c == 'y');
  Serial.println(bitRead(10, 1)); byte r = 0; bitSet(r, 3); bitSet(r, 0); bitClear(r, 0); bitWrite(r, 6, 1); Serial.println(r, BIN); Serial.println(highByte(0x1234), HEX); Serial.println(lowByte(0x1234), HEX); Serial.println(bit(5)); Serial.println(255, OCT); Serial.println(-1, HEX);
  Serial.println(map(512, 0, 1023, 0, 255)); Serial.println(map(5, 0, 10, 100, 0)); Serial.println(constrain(15, 0, 10)); Serial.println(constrain(-5, 0, 10)); Serial.println(min(3, 7)); Serial.println(max(3, 7)); Serial.println(abs(-5)); Serial.println(sq(7)); Serial.println(pow(2, 10)); Serial.println(sqrt(2), 6);
  Serial.println(isDigit('5')); Serial.println(isAlpha('5')); Serial.println(sin(1.0), 6); Serial.println(degrees(PI)); Serial.println(radians(180), 6); Serial.println(floor(-2.5)); Serial.println(ceil(2.1)); Serial.println(round(2.5)); Serial.println(round(-2.5)); Serial.println(fmod(7.5, 2)); Serial.println(atan2(1, 1), 6); Serial.println(log(10), 6); Serial.println(exp(1), 6);
  int early = 0; for (;;) { if (++early >= 4) break; } Serial.println(early); if (early == 4) if (early == 5) Serial.println("a"); else Serial.println("dangling else");
  unsigned long big = 4000000000UL; Serial.println(big); Serial.println(big + 500000000UL); long neg = -2147483647L - 1; Serial.println(neg); Serial.println(1e10); Serial.println(1.0 / 0.0); Serial.println(-0.001); Serial.println(2.675, 2); Serial.println(99.999); Serial.println(1.5f + 1.25f, 0);
  bool any = false; for (int v : counts) any |= v > 7; Serial.println(any); auto q = 2.5; Serial.println(q); static int once = 3; once *= 2; Serial.println(once); const float k = 0.1f; Serial.println(k * 3 == 0.3f); Serial.println(0.1 + 0.2 == 0.3);
}
int later(int x) { return x * x; }
void loop() {}
)_",
    R"_(3628800
12
7
12
14
16
2.8000
16
531441
2 3 5 7 11 13 17 19 23 29 
0,18,32,42,
12456
2
zero few few three-four four run many many 
31
1 2 3
8 10 12
8 4 4 1 5 
6
stopped
runs
14
14
two
5
24
*****
4.50
0.33333
2
2.50
1
-3
-1
6
3
12
96
24
3
10
1
0
2
y
98
b
y
1
1
1001000
12
34
32
377
FFFFFFFF
127
50
10
0
3
7
5
49
1024.00
1.414214
1
0
0.841471
180.00
3.141593
-3.00
3.00
3.00
-3.00
1.50
0.785398
2.302585
2.718282
4
dangling else
4000000000
205032704
-2147483648
ovf
inf
-0.00
2.67
100.00
3
1
2.50
6
1
0
)_"},
    // ---- Strings
    {"Strings", ckt::Language::Arduino, 32,
    R"_(// texts
void show(const String& s) { Serial.print("["); Serial.print(s); Serial.println("]"); }
String twice(String s) { s += s; return s; }
char buffer[20];
void setup() {
  Serial.begin(115200);
  String a = "Hello", b = String("World"), e; int n = 42; float f = 3.14159;
  show(a + ", " + b + "!"); show(a + n); show(a + ' ' + n + ' ' + f); show(String(n) + "/" + String(f, 3)); show("x" + String(5)); show(String(255, HEX)); show(String(5, BIN)); show(String(-7)); show(String('c')); show(String(2.0)); show(String(1234567.891, 1));
  Serial.println(a.length()); Serial.println(e.length()); show(a.substring(1)); show(a.substring(1, 3)); show(a.substring(3, 1)); show(a.substring(10)); Serial.println(a.charAt(1)); Serial.println(a[0]); Serial.println(a.indexOf('l')); Serial.println(a.indexOf("lo")); Serial.println(a.indexOf('l', 3)); Serial.println(a.indexOf('z')); Serial.println(a.lastIndexOf('l'));
  String c = "  trim me \r\n"; c.trim(); show(c); c.toUpperCase(); show(c); c.toLowerCase(); show(c); c.replace("m", "MM"); show(c); c.replace(" ", ""); show(c); c.remove(3); show(c); c = "abcdef"; c.remove(1, 2); show(c); c.setCharAt(0, 'X'); show(c); c[1] = 'Y'; show(c);
  Serial.println(String("123abc").toInt()); Serial.println(String("abc").toInt()); Serial.println(String("-5.75x").toFloat()); Serial.println(String("  12").toInt());
  Serial.println(a == "Hello"); Serial.println(a == b); Serial.println(a != b); Serial.println(a < b); Serial.println(a.equals("hello")); Serial.println(a.equalsIgnoreCase("hello")); Serial.println(a.startsWith("He")); Serial.println(a.endsWith("lo")); Serial.println(a.startsWith("lo")); Serial.println(e == ""); 
  show(twice(a)); show(a); a += '!'; a += 5; a += "x"; a += 1.5; show(a); a.concat("y"); a.concat(7); show(a); String d = a; d += "z"; Serial.println(a == d);
  for (unsigned int i = 0; i < b.length(); i++) { Serial.print(b[i]); Serial.print('.'); } Serial.println(); int count = 0; for (int i = 0; i < (int)b.length(); i++) if (b.charAt(i) == 'o' || b[i] == 'l') count++; Serial.println(count);
  sprintf(buffer, "%d-%03d %s %c %x", 5, 7, "ok", 'q', 255); Serial.println(buffer); snprintf(buffer, sizeof(buffer), "%5d|%-5d|%05.1f", 42, 42, 2.25); Serial.println(buffer); Serial.println(strlen(buffer)); Serial.println(strcmp("a", "b") < 0); strcpy(buffer, "copy"); strcat(buffer, "cat"); Serial.println(buffer); buffer[4] = 0; Serial.println(buffer); Serial.println(buffer[0]);
  const char* p = "literal"; Serial.println(p); Serial.println(p[2]); char ch = 'A'; ch += 2; Serial.println(ch); Serial.println(ch + 1); Serial.println(char(ch + 1)); Serial.println((int)ch); Serial.print(ch); Serial.print(5); Serial.print(2.5); Serial.print("s"); Serial.print(true); Serial.println();
  String line = "12,34,56"; int sum = 0, from = 0; while (true) { int at = line.indexOf(',', from); if (at < 0) { sum += line.substring(from).toInt(); break; } sum += line.substring(from, at).toInt(); from = at + 1; } Serial.println(sum);
  Serial.println("tab\there \"quoted\" \\ back"); Serial.println(F("flash")); Serial.println(String("a") + "b" + 'c' + 1 + 2); Serial.println(1 + 2 + String("x")  .length()); if (e.isEmpty()) Serial.println("empty"); Serial.println(atoi("77") + 1); Serial.println(atof("2.5") * 2);
}
void loop() {}
)_",
    "[Hello, World!]\n"
    "[Hello42]\n"
    "[Hello 42 3.14]\n"
    "[42/3.142]\n"
    "[x5]\n"
    "[ff]\n"
    "[101]\n"
    "[-7]\n"
    "[c]\n"
    "[2.00]\n"
    "[1234567.9]\n"
    "5\n"
    "0\n"
    "[ello]\n"
    "[el]\n"
    "[el]\n"
    "[]\n"
    "e\n"
    "H\n"
    "2\n"
    "3\n"
    "3\n"
    "-1\n"
    "3\n"
    "[trim me]\n"
    "[TRIM ME]\n"
    "[trim me]\n"
    "[triMM MMe]\n"
    "[triMMMMe]\n"
    "[tri]\n"
    "[adef]\n"
    "[Xdef]\n"
    "[XYef]\n"
    "123\n"
    "0\n"
    "-5.75\n"
    "12\n"
    "1\n"
    "0\n"
    "1\n"
    "1\n"
    "0\n"
    "1\n"
    "1\n"
    "1\n"
    "0\n"
    "1\n"
    "[HelloHello]\n"
    "[Hello]\n"
    "[Hello!5x1.50]\n"
    "[Hello!5x1.50y7]\n"
    "0\n"
    "W.o.r.l.d.\n"
    "2\n"
    "5-007 ok q ff\n"
    "   42|42   |002.2\n"
    "17\n"
    "1\n"
    "copycat\n"
    "copy\n"
    "c\n"
    "literal\n"
    "t\n"
    "C\n"
    "68\n"
    "D\n"
    "67\n"
    "C52.50s1\n"
    "102\n"
    "tab\011here \"quoted\" \\ back\n"
    "flash\n"
    "abc12\n"
    "4\n"
    "empty\n"
    "78\n"
    "5.00\n"},
    // ---- static, sizeof, volatile
    {"static, sizeof, volatile", ckt::Language::Arduino, 32,
    R"_(// more ways of writing
unsigned long before = 0;
const byte pins[] = {2, 3, 4};
const int count = sizeof(pins) / sizeof(pins[0]);
volatile int hits;
int values[10];
long sums[2][2];
char letters[] = "abc";
bool flags[4] = {true, false};
String words[3] = {"red", "green", "blue"};
float pid(float error) { static float sum = 0, last = 0; sum += error; float d = error - last; last = error; return 0.5 * error + 0.1 * sum + 0.2 * d; }
void fill(int a[], int n) { for (int i = 0; i < n; i++) a[i] = i * i; }
int sumOf(const int* a, int n);
int clampTo(int v, int lo = 0, int hi = 10) { if (v < lo) return lo; else if (v > hi) return hi; return v; }
unsigned int crc(unsigned int c, byte b) { c ^= b; for (byte i = 0; i < 8; i++) { if (c & 1) c = (c >> 1) ^ 0xA001; else c >>= 1; } return c; }
void setup() {
  Serial.begin(115200);
  Serial.println(count); for (const byte p : pins) Serial.print(p); Serial.println();
  fill(values, 10); Serial.println(values[9]); int s = 0; for (int i = 0; i < 10; ++i) s += values[i]; Serial.println(s);
  sums[1][0] = 5; sums[0][1] = sums[1][0] * 2; Serial.println(sums[0][1] + sums[1][1]);
  Serial.println(letters); Serial.println(letters[1]); Serial.println(flags[0]); Serial.println(flags[3]); for (int i = 2; i >= 0; i--) { Serial.print(words[i]); Serial.print(i ? "," : "\n"); }
  Serial.println(pid(1.0), 4); Serial.println(pid(0.5), 4); Serial.println(pid(-0.25), 4);
  Serial.println(clampTo(50)); Serial.println(clampTo(-5)); Serial.println(clampTo(50, 0, 100));
  unsigned int c = 0xFFFF; for (byte b = 1; b < 6; b++) c = crc(c, b); Serial.println(c, HEX);
  int a = 5, b = 3; a ^= b; b ^= a; a ^= b; Serial.print(a); Serial.println(b);
  int t = (a > b) ? a : b; t += (t % 2 == 0) ? 1 : -1; Serial.println(t);
  if ((a = 4)) Serial.println(a); int k = a == 4 ? 1 : a == 5 ? 2 : 3; Serial.println(k);
  long l = 1L << 20; l |= 0xF; Serial.println(l); Serial.println(l & 0xFF, BIN); Serial.println(~l); Serial.println(-l >> 3); byte w = 200; w += 100; Serial.println(w); int8_t sb = 127; sb++; Serial.println(sb); uint16_t u = 0; u--; Serial.println(u);
  hits = 0; for (int i = 0; i < 100; i++) { if (i % 15 == 0) hits += 3; else if (i % 5 == 0) hits += 2; else if (i % 3 == 0) hits++; } Serial.println(hits);
  int n = 0; n++; while (n < 5) { n++; if (n == 4) continue; } Serial.println(n);
  float x = 10; int it = 0; while (fabs(x * x - 2) > 1e-6 && it < 50) { x = (x + 2 / x) / 2; it++; } Serial.println(x, 5); Serial.println(it);
  int m[5] = {5, 2, 4, 1, 3}; for (int i = 0; i < 4; i++) for (int j = 0; j < 4 - i; j++) if (m[j] > m[j + 1]) { int h = m[j]; m[j] = m[j + 1]; m[j + 1] = h; } for (int v : m) { Serial.print(v); Serial.print(' '); } Serial.println();
  Serial.println(0b1011); Serial.println(017); Serial.println(0xFF); Serial.println(1e3); Serial.println(.5); Serial.println(5.); Serial.println('\n' == 10); Serial.println('\x41'); Serial.println("a" "b"); Serial.println(100000L); Serial.println(3u);
  Serial.println((float)7 / 2); Serial.println((int)3.99); Serial.println((int)-3.99); Serial.println(int(2.5) + 1); Serial.println((byte)300); Serial.println((char)66); Serial.println((bool)5); Serial.println((unsigned int)5 - 3); Serial.println(static_cast<int>(7.7));
  Serial.println(1 ? 2.5 : 1); Serial.println(true ? 1 : 2.5); Serial.println(5 / 2 * 2.0); Serial.println(5 / 2.0 * 2); Serial.println(1 + 2 * 3 - 4 / 2 % 3); Serial.println((1 + 2) * 3); Serial.println(10 - 5 - 2); Serial.println(2 * 3 % 4); Serial.println(1 << 2 + 1); Serial.println(5 & 3 | 8 ^ 1); Serial.println(1 < 2 == true); Serial.println(!0 == 1);
  switch ('b') { case 'a': Serial.println("a"); break; case 'b': { int z = 3; Serial.println(z); } case 'c': Serial.println("falls"); }
  switch (5) { default: Serial.println("default first"); case 1: Serial.println("one"); break; case 2: Serial.println("two"); }
  int e = 0; do { if (e == 2) { e = 10; continue; } e++; } while (e < 5); Serial.println(e);
  Serial.println(sumOf(m, 5)); { ; } ; { { Serial.println("deep"); } }
  int q = 3; q = q == 3 ? q + 1 : q; q += q++ * 0 + 1; Serial.println(q); bool on = false; on = !on; Serial.println(on); on ^= 1; Serial.println(on); Serial.println(on ? "on" : "off");
  for (char ch = 'a'; ch <= 'e'; ch++) Serial.print(ch); Serial.println(); for (float g = 0; g < 1; g += 0.25) { Serial.print(g); Serial.print(' '); } Serial.println();
}
int sumOf(const int* a, int n) { int r = 0; while (n > 0) r += a[--n]; return r; }
void loop() {}
)_",
    R"_(3
234
81
285
10
abc
b
1
0
blue,green,red
0.8000
0.3000
-0.1500
10
0
50
BB2A
35
4
4
1
1048591
1111
-1048592
-131074
44
-128
65535
74
5
1.41421
6
1 2 3 4 5 
11
15
255
1000.00
0.50
5.00
1
A
ab
100000
3
3.50
3
-3
3
44
B
1
2
7
2.50
1.00
4.00
5.00
5
9
3
2
8
9
1
1
3
falls
default first
one
10
15
deep
6
1
0
off
abcde
0.00 0.25 0.50 0.75 
)_"},
    // ---- char arrays
    {"char arrays", ckt::Language::Arduino, 32,
    R"_(// char arrays
char line[20];
char small3[4] = "abc";
char open_[] = "open";
char rows[3][8] = {"one", "two", "three"};
const char title[] PROGMEM = "A title";
const char* const menu[] = {"start", "stop"};
char letters[] = {'x', 'y', 0};
int8_t tiny = 65;
void fill(char* s) { s[0] = 'X'; }
void put(char s[], int at, char c) { s[at] = c; }
void name(char* to, int n) { sprintf(to, "n%d", n); }
void both(const char* a, char* b) { strcat(b, a); }
int countOf(const char* s, char c) { int n = 0; for (int i = 0; s[i]; i++) if (s[i] == c) n++; return n; }
int countIn(const char s[], char c) { int n = 0; for (unsigned i = 0; i < strlen(s); i++) if (s[i] == c) n++; return n; }
void reverse(char* s) { int n = strlen(s); for (int i = 0; i < n / 2; i++) { char t = s[i]; s[i] = s[n - 1 - i]; s[n - 1 - i] = t; } }
void upper(char* s) { for (int i = 0; s[i] != '\0'; i++) if (s[i] >= 'a' && s[i] <= 'z') s[i] -= 32; }
const char* wordOf(int n) { return n == 1 ? "one" : "many"; }
char* made() { static char b[8]; strcpy(b, "made"); return b; }
String quoted(const String& s) { return "'" + s + "'"; }
void addTo(int* list, int n) { for (int i = 0; i < n; i++) list[i] += 10; }
int total(const int* list, int n) { int s = 0; for (int i = 0; i < n; i++) s += list[i]; return s; }
void clear(char* s) { s[0] = 0; }
void setup() {
  Serial.begin(115200);
  strcpy(line, "hello"); fill(line); Serial.println(line); put(line, 1, 'E'); Serial.println(line); name(line, 42); Serial.println(line); both("-tail", line); Serial.println(line); Serial.println(strlen(line)); Serial.println(sizeof(line)); Serial.println(sizeof(small3)); Serial.println(sizeof(open_)); Serial.println(sizeof(rows)); Serial.println(sizeof(rows[0]));
  Serial.println(countOf(line, '-')); Serial.println(countIn("banana", 'a')); reverse(open_); Serial.println(open_); upper(open_); Serial.println(open_);
  for (int i = 0; i < 3; i++) { Serial.print(rows[i]); Serial.print(' '); } Serial.println(); strcpy(rows[1], "2"); fill(rows[2]); Serial.println(rows[1]); Serial.println(rows[2]); Serial.println(rows[2][1]); rows[0][1] = 'N'; Serial.println(rows[0]);
  Serial.println(title); Serial.println(title[2]); Serial.println(sizeof(title)); Serial.println(menu[1]); Serial.println(menu[0][2]); Serial.println(letters); Serial.println(sizeof(letters)); Serial.println(wordOf(1)); Serial.println(wordOf(2)); Serial.println(made());
  Serial.println(tiny); tiny += 100; Serial.println(tiny); Serial.println((char)66); Serial.println((int8_t)200); Serial.println((char)65 + 1); char c = 200; Serial.println((int)c); Serial.println(c > 0); Serial.println(c == 200);
  char b[12]; int n = sprintf(b, "%d,%d", 12, 345); Serial.println(n); Serial.println(b); n = snprintf(b, sizeof(b), "%s", "far too long for this"); Serial.println(n); Serial.println(b); n = snprintf(b, 5, "%s", "abcdefgh"); Serial.println(b); Serial.println(strlen(b)); Serial.println(b[5] == 'o');
  memset(b, 0, sizeof(b)); Serial.println(strlen(b)); b[0] = 'a'; b[1] = 'b'; Serial.println(b); memset(b, 'z', 3); Serial.println(b); strncpy(b, "abcdef", 2); Serial.println(b); strncpy(b, "q", 5); Serial.println(b); Serial.println((int)b[4]); strncat(b, "rstuv", 3); Serial.println(b); clear(b); Serial.println(strlen(b));
  int nums[4] = {1, 2, 3, 4}; addTo(nums, 4); Serial.println(total(nums, 4)); memset(nums, 0, sizeof(nums)); Serial.println(total(nums, 4)); memset(nums, 1, 4); Serial.println(nums[0]);
  String s = b; Serial.println(s.length()); s = "text"; s.toCharArray(b, sizeof(b)); Serial.println(b); s.toCharArray(b, 3); Serial.println(b); s = b; s += b; s += "!"; Serial.println(s); Serial.println(s + b + 1); Serial.println(quoted(b)); Serial.println(String(b) + String(open_)); if (s == "tete!") Serial.println("same"); if (String(b) == "te") Serial.println("same too"); if (strcmp(b, "te") == 0) Serial.println("strcmp"); Serial.println(strncmp("abcd", "abxy", 2)); Serial.println(strncmp("abcd", "abxy", 3) < 0);
  itoa(-255, b, 10); Serial.println(b); itoa(255, b, 16); Serial.println(b); itoa(-1, b, 16); Serial.println(b); itoa(5, b, 2); Serial.println(b); ltoa(123456L, b, 10); Serial.println(b); dtostrf(3.14159, 8, 3, b); Serial.print("["); Serial.print(b); Serial.println("]"); dtostrf(-2.5, 1, 1, b); Serial.println(b); Serial.println(atoi(b)); Serial.println(atof(b)); strcpy(b, "12x"); Serial.println(atoi(b));
  char* p = line; p[0] = 'Q'; Serial.println(line); Serial.println(p); const char* q = "literal"; Serial.println(q); q = "other"; Serial.println(q); for (char k : small3) Serial.print((int)k); Serial.println(); for (char k = 'a'; k < 'd'; k++) Serial.print(k); Serial.println();
  byte raw[4] = {72, 105, 33, 10}; Serial.write(raw, 3); Serial.println(); Serial.write("text"); Serial.println(); Serial.write('w'); Serial.println(); Serial.write(line, 2); Serial.println(); line[2] = '\0'; Serial.println(line); line[2] = 'z'; Serial.println(line); char t = line[1]; t++; Serial.println(t); line[1]++; Serial.println(line[1]); Serial.println(line[0] + line[1]); Serial.println(line[0] == 'Q' ? "yes" : "no");
  Serial.println(String(-1, HEX)); Serial.println(String(255, BIN)); Serial.println(String(35, 36)); Serial.println(String(-10)); Serial.println(String(-10L, 10)); Serial.println(35, 36); Serial.println(10, 3); Serial.println(-2, BIN); Serial.println(String((byte)200, HEX)); Serial.println(String(5, OCT));
  float f = 2.0; Serial.println(sqrt(f), 10); Serial.println(sqrt(2), 10); Serial.println(sin(f) * 1.0, 12); Serial.println(pow(f, 0.5f), 10); Serial.println(pow(f, 2) / 3, 10); Serial.println(round(2.5)); Serial.println(round(f)); Serial.println((int)round(-2.5)); Serial.println(floor(f / 3), 1); Serial.println(fmod(f, 1.5f), 10); Serial.println(atan2(f, 3.0f), 10); Serial.println(radians(f), 10); Serial.println(f / 3, 10); Serial.println(f / 3.0, 10); long r = round(2.6); Serial.println(r); Serial.println(abs(-2.5)); Serial.println(abs(-f), 8);
  for (int v = 0; v < 8; v++) switch (v) { case 0: Serial.print("a"); break; case 1 ... 3: Serial.print("b"); break; case 4: case 6 ... 7: Serial.print("c"); break; default: Serial.print("d"); } Serial.println();
}
void loop() {}
)_",
    R"_(Xello
XEllo
n42
n42-tail
8
20
4
5
24
8
1
3
nepo
NEPO
one two three 
2
Xhree
h
oNe
A title
t
8
stop
a
xy
3
one
many
made
65
-91
B
-56
66
200
1
1
6
12,345
21
far too lon
abcd
4
1
0
ab
zzz
abz
q
0
qrst
0
50
0
16843009
0
text
te
tete!
tete!te1
'te'
teNEPO
same
same too
strcmp
0
1
-255
ff
ffffffff
101
123456
[   3.142]
-2.5
-2
-2.50
12
Q42-tail
Q42-tail
literal
other
9798990
abc
Hi!
text
w
Q4
Q4
Q4z-tail
5
5
134
yes
ffffffff
11111111
z
-10
-10
Z
101
11111111111111111111111111111110
c8
5
1.4142135382
1.4142135624
0.909297406673
1.4142135382
1.3333333333
3.00
2.00
-3
0.0
0.5000000000
0.5880026221
0.0349065850
0.6666666865
0.6666666667
3
2.50
2.00000000
abbbcdcc
)_"},
    // ---- the order of things, and edges of numbers
    {"the order of things, and edges of numbers", ckt::Language::Arduino, 32,
    R"_(// evaluation order, interrupts of loops, numbers at their edges, static things
int calls = 0;
int f(int x) { calls = calls * 10 + x; return x; }
bool yes(int x) { f(x); return true; }
bool no(int x) { f(x); return false; }
int depth(int n) { if (n == 0) return 0; return 1 + depth(n - 1); }
long fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
int find(const int a[], int n, int x) { for (int i = 0; i < n; i++) { if (a[i] == x) return i; } return -1; }
void swapped(int a[], int i, int j) { int t = a[i]; a[i] = a[j]; a[j] = t; }
int m2[3][3] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}};
int trace(int m[3][3]) { int s = 0; for (int i = 0; i < 3; i++) s += m[i][i]; return s; }
int rowSum(int r[3]) { return r[0] + r[1] + r[2]; }
enum class Colour { Red, Green = 4, Blue };
enum Day : byte { MON = 1, TUE, WED };
Colour colour = Colour::Green;
Day day = TUE;
const float RATIO = 1.0 / 3;
const unsigned long LONG = 5UL * 60 * 1000;
int hist[5];
void setup() {
  Serial.begin(115200);
  if (no(1) && yes(2)) f(9); if (yes(3) || yes(4)) f(5); Serial.println(calls); calls = 0; int r = f(1) + f(2) * f(3); Serial.println(calls); Serial.println(r); calls = 0; r = yes(1) ? f(2) : f(3); Serial.println(calls);
  Serial.println(depth(50)); Serial.println(fib(15)); int a[] = {5, 3, 8, 1}; Serial.println(find(a, 4, 8)); Serial.println(find(a, 4, 9)); swapped(a, 0, 3); Serial.println(a[0]); Serial.println(a[3]); Serial.println(trace(m2)); Serial.println(rowSum(m2[1])); swapped(m2[2], 0, 2); Serial.println(m2[2][0]);
  Serial.println((int)colour); if (colour == Colour::Green) Serial.println("green"); colour = Colour::Blue; Serial.println(static_cast<int>(colour)); switch (colour) { case Colour::Red: Serial.println("r"); break; case Colour::Blue: Serial.println("b"); break; default: break; } Serial.println(day); Serial.println(day + 1); Serial.println(day == TUE); Serial.println(sizeof(day));
  Serial.println(RATIO, 7); Serial.println(LONG); Serial.println(LONG / 1000 / 60); const int k = 3; int b[k * 2]; for (int i = 0; i < k * 2; i++) b[i] = i * i; Serial.println(b[k * 2 - 1]);
  int i = 5; i = i++ + i++; Serial.println(i > 9); i = 3; int j = i++ * 2; Serial.println(j); Serial.println(i); j = ++i * 2; Serial.println(j); a[1] = 7; i = 1; a[i]++; ++a[i]; a[i] += a[i]; Serial.println(a[1]); a[i++] = 0; Serial.println(i); Serial.println(a[1]); i = 0; a[++i] = 4; Serial.println(a[1]); j = a[0]-- + --a[0]; Serial.println(j); hist[2] += 3; hist[f(2)]++; Serial.println(hist[2]);
  byte x = 250; for (int n = 0; n < 10; n++) x++; Serial.println(x); x = 5; x -= 10; Serial.println(x); x = ~0; Serial.println(x); x >>= 1; Serial.println(x); x = 1 << 7; Serial.println(x); x <<= 1; Serial.println(x); x = 200; Serial.println(x * 2); Serial.println((byte)(x * 2)); x *= 2; Serial.println(x); x /= 3; Serial.println(x); x = -1; Serial.println(x); x = 3.99; Serial.println(x);
  unsigned long t0 = 4294967290UL, t1 = 5; Serial.println(t1 - t0); if (t1 - t0 >= 11) Serial.println("rolled over"); long s = -7; Serial.println(s % 3); Serial.println(s / 2); Serial.println(s >> 1); Serial.println((unsigned long)s); unsigned int u = 3; Serial.println(u - 4); Serial.println(u > -1); Serial.println((int)u > -1); Serial.println(-1 < 0u);
  int big = 2147483647; big++; Serial.println(big); Serial.println(big - 1); long long L = 1LL << 40; Serial.println((long)(L >> 20)); Serial.println((long)(L / 1000000)); L = L * L; Serial.println((long)L); uint64_t U = 0; U--; Serial.println((unsigned long)(U >> 40)); Serial.println((float)U); Serial.println((float)(U >> 1), 0); int16_t sh = 32767; sh++; Serial.println(sh); sh = 70000; Serial.println(sh); uint8_t lo = 0x1234; Serial.println(lo, HEX); int8_t neg = 0xF0; Serial.println(neg); Serial.println(neg >> 2); Serial.println((uint8_t)neg >> 2);
  float g = 16777216.0f; g = g + 1; Serial.println(g, 1); g = 0.1f + 0.2f; Serial.println(g, 9); double d = 0.1 + 0.2; Serial.println(d, 15); g = 1e20; Serial.println(g); g = 1.0f / 3; Serial.println(g * 3 == 1.0f); Serial.println((int)(0.1 * 3 * 10)); Serial.println((int)(2.3 * 100)); Serial.println((int)(2.3f * 100)); Serial.println(7 / 2 * 2.0f); Serial.println(1 / 2 + 1 / 2.0); int pct = 50; Serial.println(pct / 100 * 255); Serial.println(pct * 255 / 100); Serial.println(pct / 100.0 * 255);
  for (int p = 0; p < 3; p++) { for (int q = 0; q < 3; q++) { if (q == 1) continue; if (p == 1) break; Serial.print(p * 10 + q); Serial.print(' '); } } Serial.println(); int w = 0; while (w < 100) { w += 7; if (w % 5 == 0) break; } Serial.println(w); do w -= 4; while (w > 0); Serial.println(w); for (int p = 10; p--;) Serial.print(p); Serial.println(); for (unsigned p = 3; p < 4; p--) Serial.print(p); Serial.println(); int p = 0, q = 9; for (; p < q; p++, q--); Serial.println(p); Serial.println(q);
  int y = 5; { int y = 6; { int y = 7; Serial.print(y); } Serial.print(y); } Serial.println(y); for (int y = 0; y < 2; y++) Serial.print(y); Serial.println(y); int c = 1, e = 2, h = 3; c = e = h; Serial.println(c + e + h); c += e -= 1; Serial.println(c); Serial.println((c, e)); bool o = 1, v = 0; Serial.println(o & v | o ^ v); Serial.println(!o == v); Serial.println(o + o); Serial.println(c > e > h);
}
void loop() {}
)_",
    R"_(135
123
7
12
50
610
2
-1
1
5
15
15
9
4
green
5
b
2
3
1
1
0.3333333
300000
5
25
1
6
4
10
18
2
0
4
0
4
4
251
255
127
128
0
400
144
144
48
255
3
11
rolled over
-1
-3
-4
4294967289
4294967295
0
1
0
-2147483648
2147483647
1048576
1099511
0
16777215
ovf
ovf
-32768
4464
34
-16
-4
60
16777216.0
0.300000012
0.300000000000000
ovf
1
3
229
230
6.00
0.50
0
127
127.50
0 2 20 22 
35
-1
9876543210
3210
5
4
765
015
9
5
2
1
1
2
0
)_"},
    // ---- random arithmetic
    {"random arithmetic", ckt::Language::Arduino, 32,
    R"_(void setup() {
  Serial.begin(2000000);
  int32_t v0 = 1651869LL;
  short v1 = (v0 != v0);
  uint16_t v2 = (v0 + v0);
  uint32_t v3 = (unsigned int)(v2);
  int32_t v4 = -(v0);
  int16_t v5 = v3;
  unsigned int v6 = (v5 < v0);
  v2 = v6;
  Serial.println(((int16_t((0x8000L * v5))) ? ((~(v6) + (v1 || v5))) : (-(v0))));
  Serial.println((v5 * v4));
  v6 ^= ((v1 - v5) != (v4 < v0));
  Serial.println((long)(((+(v2)) ? ((v5 << 16)) : (3219256))));
  Serial.println((int)((int8_t)(+((v2 - 0x7fa2c)))));
  v6 = (((618L * v1) | (v4 < 128)) < (((v5 << 27)) ? ((v2 <= v1)) : ((v5 & 2U))));
  Serial.println(((v6 + v1) < -(3.06f)));
  Serial.println((uint8_t(15) / (v0 > v6)));
  Serial.println(((17371ULL + v6) != (v6 << 12)));
  v4 = (((7 && v0) / ((v2) ? (v3) : (v2))) - int32_t((v1 + 1000)));
  Serial.println((v5 <= v2));
  Serial.println(((v3 < v2) % (v3 <= v5)));
  Serial.println(!((v1 || !((v5 > v0)))));
  v4 = long((((v5) ? (v5) : (v1)) | (v3 || 11.6)));
  Serial.println(((v5) ? ((v1 || v3)) : ((v4 + 8L))));
  v1 -= ((v2 - v0) + (69U || 0x7154));
  Serial.println((+(((v0 ^ 65535U) || ((v1) ? (v2) : (v1)))) >> 23));
  v2 = (uint16_t)(v5);
  Serial.println((93L <= ((+((32767 && v1))) ? (((128 * v2) / (v2 >= 7449))) : (+((127 % v1))))));
  v6 = (((153688124 * 7L) * (v5 | '0')) - ((v2 | v4) - v1));
  Serial.println((!(v5) + ((((16U << 13)) ? ((v1 + v0)) : ((char)(v4))) + ((3.87 * v2) + !(v5)))), 6);
  v2 = v3++;
  Serial.println(v1);
  v4 = v0++;
  Serial.println((!((v5 | 65536UL)) | ((v0 - 0) << 5)));
  Serial.println((int)(int8_t((((v5 < v5) ^ 51479UL) < (v5 + (v4 ^ v3))))));
  Serial.println((long)(((((31.0 < v3) - (0x124bL * 40000)) & ((v2 > v3) << 2)) ^ ((((v0 % v4) >> 2)) ? (((v5 > v3) < v0)) : ((unsigned long long)((v3 != 604828)))))));
  Serial.println((255 == (32768 >> 27)));
  Serial.println(v0);
  v5 >>= 10;
  Serial.println((long)(((v6) ? (+((~(0LL) <= v0))) : (((32768ULL && (v4 % v5)) ^ ((v6 + 16) ^ (v2 ^ 0x14da3b0LL)))))));
  Serial.println((+(v1) <= -(v6)));
  v3++;
  Serial.println((v5 == (v4 + v1)));
  v4 = (((v2 & v5) | (0x7fffL - v6)) != ((v2 && v4) - (v0 >> 15)));
  Serial.println(((uint8_t)(((v3 >> 4) < (v5 + v3))) || (((v6 ^ v4) >> 23) < (v4 > (v2 - v1)))));
  Serial.println(((+((v1 + v4)) - -((double)(v2))) - ((((v0) ? (v4) : (v4)) / (v1 << 16)) - -(((5LL) ? (v5) : (v2))))), 6);
  v3 = ((((v3 || v0)) ? ((0xf > v1)) : (v3)) - ((v6 < v2) - (40736 % 1)));
  Serial.println((-(((v1 != v0) | (v1 << 22))) >> 18));
  v1 += ((v1 | v4) % (v6 / 63U));
  Serial.println((v3 > v5));
  Serial.println((v6 >> 15));
  Serial.println(((((v2 > v4) * -(v3)) || (((v1) ? (v3) : (v0)) * (v1 > v4))) * ((v1 == (v4 | v4)) << 14)));
  Serial.println((uint16_t)(v0));
}
void loop() {}
)_",
    R"_(4293315427
-1548374162
1765408768
-43
0
15
1
0
0
0
1
0
1
1769586.060000
13467
52859840
1
1
0
1651870
1
1
0
1
40380.000000
-2481
0
67456
0
13470
)_"},
    // ---- random arithmetic on an Uno
    {"random arithmetic on an Uno", ckt::Language::Arduino, 16,
    R"_(void setup() {
  Serial.begin(2000000);
  uint16_t v0 = (1L + 0x2abdUL);
  long long v1 = v0;
  long long v2 = (v0 * v0);
  char v3 = v2;
  uint8_t v4 = v2;
  short v5 = +(255L);
  int8_t v6 = ('z' > v4);
  unsigned int v7 = (v1 * 0x64);
  char v8 = (38086 == v5);
  unsigned long v9 = ((v1) ? (256) : (v2));
  Serial.println((long)((v1 + v4)));
  v5 = bool(-(double(v2)));
  Serial.println((long)((((((v3 ^ 466LL) ^ (v7 << 14))) ? (((v4 >= v7) | v2)) : (((v8 | v3) < v5))) * -(((v3 >> 1) == (v8 << 4))))));
  Serial.println(((v6 > v6) || (5055 * v0)));
  v0 = (((v4 >= v3) ^ v7) && ((3 / 0x3) - (v9 < v7)));
  Serial.println((v8 | v4));
  Serial.println((1068 | v3));
  v1--;
  Serial.println(((((((v7) ? (280048) : (v9))) ? ((v5 & v9)) : ((v9 >> 11))) - (((v7 * v4)) ? (!(v8)) : (word(v8)))) >> 14));
  Serial.println((long)((425327LL + v5)));
  Serial.println((32.69 + v7), 6);
  Serial.println((long)((v1 >> 39)));
  Serial.println((long)((v2 / v4)));
  --v5;
  Serial.println((int)(v4));
  Serial.println((int)(v4));
  Serial.println(((((((v9 | v1)) ? (v3) : ((v8 ^ 2147483647UL))) / ((v2 - 20.5) + +(65535UL)))) ? (((((v4 != 42.97) && (v0 + 1749L))) ? ((1142957 < (v1 || v6))) : ((((v9 % v7)) ? (((v2) ? (556UL) : (v7))) : ((bool)(2147483647L)))))) : ((-(+(43.06)) + (v0 + (v9 - v3))))), 6);
  v5 ^= -((v1 != v4));
  Serial.println(((v1 >= v1) <= ((6.49f) ? (30.32) : (v6))));
  v7 = v5--;
  Serial.println((256 >> 0));
  v5 = v3--;
  Serial.println((int16_t)(v9));
  v6 += (12.48 + (unsigned int)(v0));
  Serial.println((((v7 || v9) >= ((v4) ? (v0) : (v3))) * ((v3 >> 0) & (7844504 + v6))));
  v8 |= ((v1 / 3LL) <= (v8 <= 42));
  Serial.println(((((v6 * v6)) ? ((52165 | v7)) : ((v3 > v9))) % 0x64));
  Serial.println((((((v8 ^ v5)) ? ((v3 & 1)) : (~(v9))) >= (uint8_t)((int)(v4))) && (((v1 / 1) > (v1 * v7)) * (+(6.6) + uint16_t(v6)))));
  v3 = (((v7 & v5) - ((v0) ? (14.4) : (v1))) >= (int32_t)(100000));
  Serial.println((((long long)(((v1) ? (v6) : (348095040U))) | ((v7 <= 6.4) ^ v2)) > (((165005872UL == v5) >= v3) || v0)));
  v9 = --v6;
  Serial.println((long)(((int)(v5) % v2)));
  Serial.println((long)((+((v1 & v6)) >> 15)));
  Serial.println((int)((uint8_t)(v6)));
  Serial.println((((v6 + 916) <= (v1 >> 5)) << 10));
  v3 = (((unsigned int)('0') - (v3 >> 3)) ^ ((7L >> 15) <= (v7 || v5)));
  Serial.println(((((v6 * v5) * (v5 * 0ULL)) || !((100 + v3))) * !(((v8 <= v2) ^ (v6 == '+')))));
  Serial.println((-(v6) >> 14));
  v9 = ++v3;
  Serial.println((int)(v6));
  v3 = v0--;
  Serial.println((v0 ^ 32768U));
  v1 = (((v1 + v4) + (10 <= 32768L)) <= ((int32_t)(43.68) * (short)(48838136)));
  Serial.println((long)(((uint8_t)(((40000L + 0x18U) | (v3 * v6))) & v2)));
  v8 *= (((v8) ? (1000) : (v3)) > (33221 & 40000UL));
  Serial.println((int)((byte)((v7 <= v4))));
}
void loop() {}
)_",
    R"_(10946
0
1
4
1068
262143
425328
45656.691406
0
14657
4
4
0.000000
1
256
256
1
35
0
1
4
0
12
0
0
-1
12
32767
0
0
)_"},
    // ---- random sprintf()
    {"random sprintf()", ckt::Language::Arduino, 32,
    R"_(char b[60];
void setup() { Serial.begin(115200);
Serial.print(snprintf(b, 60, "%-#04.3i", (unsigned long)(-1LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%4s", "x")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 1.e", 3.14159)); Serial.print(b); Serial.println("|");
{ char how[] = "%-+ 8X"; Serial.print(snprintf(b, 60, how, (uint32_t)(1LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "%12.6f"; Serial.print(snprintf(b, 60, how, 0.0)); Serial.print(b); Serial.println("|"); }
{ char how[] = "%#20i"; Serial.print(snprintf(b, 60, how, (int)(5LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%-o", (uint32_t)(-2147483648LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%-+ 1.0G"; Serial.print(snprintf(b, 60, how, -0.0)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%#08.ho", (long)(-32768LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%20s"; Serial.print(snprintf(b, 60, how, "")); Serial.print(b); Serial.println("|"); }
{ char how[] = "%.0s"; Serial.print(snprintf(b, 60, how, "")); Serial.print(b); Serial.println("|"); }
{ char how[] = "% 20.3F"; Serial.print(snprintf(b, 60, how, -2.5)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%20.1s", "a longer text")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 20f", 3.5638129819915475e-08)); Serial.print(b); Serial.println("|");
{ char how[] = "%+#.12G"; Serial.print(snprintf(b, 60, how, 123456.789)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%4.12s", "abc")); Serial.print(b); Serial.println("|");
{ char how[] = "%+04.6g"; Serial.print(snprintf(b, 60, how, 0.1)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%20.e", 1.5)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%- 12.llu", (long long)(-99LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%.6u", (long)(32767LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% .3hhu", (unsigned long)(255LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%+#.hi", (long)(-1LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% o", (long)(2147483647LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%8hx"; Serial.print(snprintf(b, 60, how, (uint32_t)(2147483647LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%-#01lld", (long long)(40000LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%12.1X", (int)(-136679737LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%8.i"; Serial.print(snprintf(b, 60, how, (unsigned long)(-42LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "% 0.0hhd", (uint32_t)(-2147483648LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%-+ .g"; Serial.print(snprintf(b, 60, how, 3.14159)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%-#0.6x", (int)(-32768LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%4c"; Serial.print(snprintf(b, 60, how, 'a')); Serial.print(b); Serial.println("|"); }
{ char how[] = "%12u"; Serial.print(snprintf(b, 60, how, (long)(-1636929469LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%-4.6ho", (long)(1000LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 020.12F", 3.14159)); Serial.print(b); Serial.println("|");
{ char how[] = "%1.6s"; Serial.print(snprintf(b, 60, how, "abc")); Serial.print(b); Serial.println("|"); }
{ char how[] = "%8.6f"; Serial.print(snprintf(b, 60, how, 1.5)); Serial.print(b); Serial.println("|"); }
{ char how[] = "%.1llx"; Serial.print(snprintf(b, 60, how, (long long)(123456789LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%-.1s", "abc")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%20c", 65)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%*llX", 1, (long long)(-2147483648LL))); Serial.print(b); Serial.println("|");
{ char how[] = "% .12u"; Serial.print(snprintf(b, 60, how, (uint32_t)(-32768LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%020.6hi", (unsigned long)(7LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%- 1.3g", 3.14159)); Serial.print(b); Serial.println("|");
{ char how[] = "%-+ 1.E"; Serial.print(snprintf(b, 60, how, 1e-5)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%-#0G", 3.14159)); Serial.print(b); Serial.println("|");
{ char how[] = "%- 4.12e"; Serial.print(snprintf(b, 60, how, -0.0)); Serial.print(b); Serial.println("|"); }
{ char how[] = "%08.12hu"; Serial.print(snprintf(b, 60, how, (long)(40000LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "% .12f"; Serial.print(snprintf(b, 60, how, -295.4842844790435)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%.1i", (uint32_t)(34LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%+8.12hx", (long)(7LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%- #0.3d"; Serial.print(snprintf(b, 60, how, (uint32_t)(1000LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%+ 012.12F", -0.0)); Serial.print(b); Serial.println("|");
{ char how[] = "% 020.li"; Serial.print(snprintf(b, 60, how, (unsigned long)(-538695145LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%20.0hho", (long)(-2147483648LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%0o"; Serial.print(snprintf(b, 60, how, (int)(1LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%.3G", 1e22)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%-+.3ld", (int)(1LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%+020.0E", 1e10)); Serial.print(b); Serial.println("|");
{ char how[] = "% 0F"; Serial.print(snprintf(b, 60, how, 1e-5)); Serial.print(b); Serial.println("|"); }
{ char how[] = "%#1o"; Serial.print(snprintf(b, 60, how, (int)(123456789LL))); Serial.print(b); Serial.println("|"); }
}
void loop() {}
)_",
    R"_(4-001|
4   x|
6 3e+00|
81       |
12    0.000000|
20                   5|
1120000000000|
2-0|
8 0100000|
20                    |
0|
20              -2.500|
20                   a|
20            0.000000|
14+123456.789000|
4 abc|
4+0.1|
20               2e+00|
2018446744073709551517|
6032767|
3255|
2-1|
1117777777777|
8    ffff|
540000|
12    F7DA6EC7|
8     -42|
1 |
2+3|
100xffff8000|
4   a|
12  2658037827|
6001750|
20 000003.141590000000|
3abc|
81.500000|
775bcd15|
1a|
20                   A|
16FFFFFFFF80000000|
12004294934528|
20              000007|
5 3.14|
6+1E-05|
73.14159|
19-0.000000000000e+00|
12000000040000|
17-295.484284479043|
234|
12000000000007|
5 1000|
15-0.000000000000|
20          -538695145|
20                    |
11|
51E+22|
4+001|
20+000000000000001E+10|
9 0.000010|
100726746425|
)_"},
    // ---- random sprintf() on an Uno
    {"random sprintf() on an Uno", ckt::Language::Arduino, 16,
    R"_(char b[60];
void setup() { Serial.begin(115200);
Serial.print(snprintf(b, 60, "%12X", (int)(0LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
{ char how[] = "a %% b"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%8.6lX", (long)(32767LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 0.1u", (int)(1LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%hhu", (int)(-6380LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%d%%"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
{ char how[] = "%#1.6o"; Serial.print(snprintf(b, 60, how, (int)(-1LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%20c", '%')); Serial.print(b); Serial.println("|");
{ char how[] = "%+.6hho"; Serial.print(snprintf(b, 60, how, (int)(255LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
{ char how[] = "%d%%"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%+ .d", (int)(-1LL))); Serial.print(b); Serial.println("|");
{ char how[] = "% 0.1hhu"; Serial.print(snprintf(b, 60, how, (int)(-1LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "a %% b", 7)); Serial.print(b); Serial.println("|");
{ char how[] = "100%%"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%20.1s", "")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%.0hi", (int)(5LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%-1s"; Serial.print(snprintf(b, 60, how, "x")); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%-s", "abc")); Serial.print(b); Serial.println("|");
{ char how[] = "%0.0X"; Serial.print(snprintf(b, 60, how, (int)(255LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "100%%"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%#.1X", (int)(-32768LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 4.6hu", (int)(0LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 12lX", (long)(-1249381941LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%4s", "abc")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%+4.6u", (int)(7LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%#hho", (int)(8LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "a %% b", 7)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%20.3u", (int)(-1LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% 020X", (int)(32767LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%-#8hi", (int)(-25536LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%.3s", "a longer text")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "a %% b", 7)); Serial.print(b); Serial.println("|");
{ char how[] = "%-+ 4.3d"; Serial.print(snprintf(b, 60, how, (int)(-25536LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%+#020.0lu", (long)(32767LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%1.hX"; Serial.print(snprintf(b, 60, how, (int)(-13035LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%s", "x")); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "% #.6ho", (int)(-1LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%-0.hhX"; Serial.print(snprintf(b, 60, how, (int)(0LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "%d%%"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%1s", "")); Serial.print(b); Serial.println("|");
{ char how[] = "%020hd"; Serial.print(snprintf(b, 60, how, (int)(1000LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "%-+.12d"; Serial.print(snprintf(b, 60, how, (int)(0LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "%-.1lo"; Serial.print(snprintf(b, 60, how, (long)(-2147483648LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "%#0.hho"; Serial.print(snprintf(b, 60, how, (int)(255LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "%20.3o", (int)(-227LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%4.0X", (int)(0LL))); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%4.o", (int)(0LL))); Serial.print(b); Serial.println("|");
{ char how[] = "%o"; Serial.print(snprintf(b, 60, how, (int)(-1LL))); Serial.print(b); Serial.println("|"); }
{ char how[] = "%d%%"; Serial.print(snprintf(b, 60, how, 7)); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "%c", 65)); Serial.print(b); Serial.println("|");
Serial.print(snprintf(b, 60, "100%%", 7)); Serial.print(b); Serial.println("|");
{ char how[] = "%+#4.1u"; Serial.print(snprintf(b, 60, how, (int)(255LL))); Serial.print(b); Serial.println("|"); }
Serial.print(snprintf(b, 60, "a %% b", 7)); Serial.print(b); Serial.println("|");
}
void loop() {}
)_",
    R"_(12           0|
4100%|
5a % b|
8  007FFF|
11|
559156|
27%|
70177777|
20                   %|
6000377|
4100%|
27%|
2-1|
565535|
5a % b|
4100%|
20                    |
15|
1x|
4100%|
3abc|
2FF|
4100%|
60X8000|
6000000|
12    B587F1CB|
4 abc|
6000007|
3010|
5a % b|
20               65535|
2000000000000000007FFF|
8-25536  |
3a l|
5a % b|
6-25536|
4100%|
20               32767|
4CD15|
1x|
4100%|
70177777|
0|
27%|
1 |
2000000000000000001000|
13+000000000000|
1120000000000|
40377|
20              177435|
4100%|
4    |
4    |
6177777|
27%|
4100%|
1A|
4100%|
4 255|
5a % b|
)_"},
};
