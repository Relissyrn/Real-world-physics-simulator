// The SPI of an ATmega328P with somebody who answers: a memory card whose chip select is at pin 9, and an A/D converter MCP3008 at pin 10.
#include <avr/io.h>
#include <util/delay_basic.h>

static void put(char c) {
  while (!(UCSR0A & 1 << UDRE0)) {}
  UDR0 = c;
}
static void say(unsigned v) {
  for (unsigned d = 10000; d; d /= 10)
    if (v >= d || d == 1) put('0' + v / d % 10);
  put(' ');
}
static unsigned char swap(unsigned char b) {
  SPDR = b;
  while (!(SPSR & 1 << SPIF)) {}
  return SPDR;
}
static void chip(unsigned char pin, bool down) {
  if (down) PORTB &= ~(1 << pin);
  else PORTB |= 1 << pin;
}

// ---- The card
static unsigned char ask(unsigned char command, unsigned long argument, unsigned char sum = 0xff) {
  unsigned char r = 0xff;
  while (swap(0xff) != 0xff) {}
  swap(0x40 | command);
  for (signed char k = 24; k >= 0; k -= 8) swap(argument >> k);
  swap(sum);
  for (unsigned char k = 0; k < 10 && r == 0xff; k++) r = swap(0xff);
  return r;
}
static unsigned rest(unsigned char n) {  // what comes behind an answer
  unsigned s = 0;
  while (n--) s = s * 2 + swap(0xff);
  return s;
}
static unsigned char page[512];
static bool load(unsigned long at) {
  if (ask(17, at)) return false;
  while (swap(0xff) != 0xfe) {}
  for (unsigned k = 0; k < 512; k++) page[k] = swap(0xff);
  rest(2);
  return true;
}
static bool store(unsigned long at) {
  if (ask(24, at)) return false;
  swap(0xfe);
  for (unsigned k = 0; k < 512; k++) swap(page[k]);
  rest(2);
  return (swap(0xff) & 0x1f) == 5;
}
static unsigned sum() {
  unsigned s = 0;
  for (unsigned k = 0; k < 512; k++) s = s * 3 + page[k];
  return s;
}

static unsigned measure(unsigned char channel) {
  chip(2, true);
  swap(1);
  unsigned v = (swap(0x80 | channel << 4) & 3) << 8;
  v |= swap(0);
  chip(2, false);
  return v;
}

int main() {
  UBRR0 = 16, UCSR0A = 1 << U2X0, UCSR0C = 3 << UCSZ00, UCSR0B = 1 << TXEN0;  // 115200 baud, or nearly
  PORTB = 1 << 1 | 1 << 2, DDRB = 1 << 1 | 1 << 2 | 1 << 3 | 1 << 5;
  SPCR = 1 << SPE | 1 << MSTR | 3;                                            // 125 kHz until it is awake
  for (unsigned char k = 0; k < 100; k++) _delay_loop_2(4000);                // 100 ms
  for (unsigned char k = 0; k < 10; k++) swap(0xff);
  chip(1, true);
  say(ask(0, 0, 0x95)), say(ask(8, 0x1aa, 0x87)), say(rest(4));
  unsigned tries = 0;
  do ask(55, 0), tries++;
  while (ask(41, 0x40000000) && tries < 10000);
  say(tries > 1 && tries < 10000), say(ask(58, 0)), say(rest(4));
  SPCR = 1 << SPE | 1 << MSTR, SPSR = 1 << SPI2X;                             // 8 MHz
  say(load(0)), say(page[510]), say(page[511]), say(sum());
  for (unsigned k = 0; k < 512; k++) page[k] = k * 7 >> 2;
  say(store(5)), say(sum());
  for (unsigned k = 0; k < 512; k++) page[k] = 0;
  say(load(5)), say(sum()), say(page[300]);
  chip(1, false), swap(0xff);
  put('\n');
  SPCR = 1 << SPE | 1 << MSTR | 1, SPSR = 0;                                  // 1 MHz
  for (unsigned char k = 0; k < 12; k++) {
    say(measure(0)), say(measure(5));
    _delay_loop_2(12400);                                                     // 3.1 ms
  }
  put('\n');
  while (true) {}
}
