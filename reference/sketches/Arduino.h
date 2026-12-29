// What the sketches of this folder need of the Arduino core, for a compiler of this computer: see make.py.
#pragma once
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

typedef uint8_t byte;
typedef bool    boolean;
#define PROGMEM
#define F(text) text
#define HEX 16
#define BIN 2
#define pgm_read_byte(at) (*(const uint8_t*)(at))
#define pgm_read_word(at) (*(const uint16_t*)(at))

class String {
  std::string s;
  static std::string made(double x, int digits) {
    char b[64];
    snprintf(b, sizeof b, "%.*f", digits, x);
    return b;
  }

public:
  String(const char* t = "") : s(t ? t : "") {}
  String(const std::string& t) : s(t) {}
  explicit String(char c) : s(1, c) {}
  explicit String(int n) : s(std::to_string(n)) {}
  explicit String(unsigned n) : s(std::to_string(n)) {}
  explicit String(long n) : s(std::to_string(n)) {}
  explicit String(unsigned long n) : s(std::to_string(n)) {}
  explicit String(float x, int digits = 2) : s(made(x, digits)) {}
  explicit String(double x, int digits = 2) : s(made(x, digits)) {}
  const char* c_str() const { return s.c_str(); }
  unsigned    length() const { return (unsigned)s.size(); }
  char        operator[](unsigned i) const { return s[i]; }
  String&     operator+=(const String& b) { return s += b.s, *this; }
  String&     operator+=(const char* b) { return s += b, *this; }
  String&     operator+=(char b) { return s += b, *this; }
  String&     operator+=(int b) { return s += std::to_string(b), *this; }
  bool        operator==(const String& b) const { return s == b.s; }
  template <class T> String operator+(const T& b) const { String r = *this; return r += String(b), r; }
};
inline String operator+(const char* a, const String& b) { return String(a) += b; }

struct Printer {
  void   begin(long) {}
  size_t write(int b) { return putchar(b), 1; }
  size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, stdout); }
  void   print(const char* s) { fputs(s, stdout); }
  void   print(const String& s) { print(s.c_str()); }
  void   print(char c) { putchar(c); }
  void   print(double x, int digits = 2) { ::printf("%.*f", digits, x); }
  void   print(unsigned long n, int base = 10) {
    if (n >= (unsigned long)base) print(n / base, base);
    putchar("0123456789ABCDEF"[n % base]);
  }
  void print(long n, int base = 10) {
    if (base == 10 && n < 0) putchar('-'), n = -n;
    print((unsigned long)n, base);
  }
  void print(int n, int base = 10) { print((long)n, base); }
  void print(unsigned n, int base = 10) { print((unsigned long)n, base); }
  void print(unsigned char n, int base = 10) { print((unsigned long)n, base); }
  void println() { print("\r\n"); }
  template <class T> void println(const T& x) { print(x), println(); }
  template <class T> void println(const T& x, int how) { print(x, how), println(); }
  void printf(const char* form, ...) {
    va_list all;
    va_start(all, form), vprintf(form, all), va_end(all);
  }
};
using Print = Printer;
inline Printer Serial;
