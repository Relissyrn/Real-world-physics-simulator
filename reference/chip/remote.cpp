// An ATmega328P that hears a remote control and answers it, by its registers alone. The output of an infrared receiver is at pin 2 (INT0), an
// infrared LED at pin 3 (OC2B). Timer 1 measures the flashes and the pauses in half microseconds; timer 2 lets the LED flicker 38,000 times a
// second. What it has understood it says over the serial port, address and command: "00 45". If the command is odd, it answers with the next one.
#include <avr/interrupt.h>
#include <avr/io.h>

static volatile unsigned char got, address, command;  // got: a message is complete
static unsigned long          bits;
static unsigned char          count, state;  // 0: it waits for the long flash, 1: for the pause after it, 2: the bits come
static unsigned               last;

static bool about(unsigned ticks, unsigned us) { return ticks > us * 2u - us / 2u && ticks < us * 2u + us / 2u; }  // within a quarter

ISR(INT0_vect) {
  const unsigned now = TCNT1, t = now - last;
  last = now;
  if (PIND & 1 << PD2) {  // a flash has ended: the receiver lets go of its output
    if (state == 0 && about(t, 9000)) state = 1;
    else if (state == 2 && !about(t, 562)) state = 0;
    else if (state == 2 && count == 32) {
      const unsigned char a = bits, c = bits >> 16;
      if ((unsigned char)(bits >> 8) == (unsigned char)~a && (unsigned char)(bits >> 24) == (unsigned char)~c) address = a, command = c, got = 1;
      state = 0;
    }
    return;
  }
  if (state == 1) {  // a pause has ended
    state = about(t, 4500) ? 2 : 0, count = 0, bits = 0;
  } else if (state == 2) {
    if (about(t, 1687)) bits |= 1ul << count, ++count;
    else if (about(t, 562)) ++count;
    else state = 0;
  }
}

static void put(char c) {
  while (!(UCSR0A & 1 << UDRE0)) {}
  UDR0 = c;
}
static void say(unsigned char v) {
  for (signed char shift = 4; shift >= 0; shift -= 4) {
    const unsigned char d = v >> shift & 15;
    put(d < 10 ? '0' + d : 'A' + d - 10);
  }
}
static void wait(unsigned us) {  // 30 ms at most
  const unsigned from = TCNT1;
  while (TCNT1 - from < us * 2u) {}
}
static void flash(unsigned us) {
  TCCR2A |= 1 << COM2B1;  // the timer has the pin
  wait(us);
  TCCR2A &= ~(1 << COM2B1);
}
static void send(unsigned char a, unsigned char c) {  // as NEC does: 9 ms of light, 4.5 ms of darkness, 32 bits with the lowest first, one flash more
  const unsigned long all = a | (unsigned long)(unsigned char)~a << 8 | (unsigned long)c << 16 | (unsigned long)(unsigned char)~c << 24;
  flash(9000), wait(4500);
  for (unsigned char k = 0; k < 32; k++) flash(562), wait(all >> k & 1 ? 1687 : 562);
  flash(562);
}

int main() {
  UBRR0 = 16, UCSR0A = 1 << U2X0, UCSR0B = 1 << TXEN0;  // 115,200 baud
  DDRD |= 1 << PD3;                                     // the LED: dark between the flashes
  TCCR1B = 1 << CS11;                                   // timer 1: a tick is half a microsecond
  TCCR2A = 1 << WGM20, TCCR2B = 1 << WGM22 | 1 << CS20; // timer 2 counts up to OCR2A and down again: 16 MHz / (2 * 210) = 38.1 kHz
  OCR2A = 210, OCR2B = 70;                              // lit for a third of the time
  EICRA = 1 << ISC00, EIMSK = 1 << INT0;                // every change at pin 2
  sei();
  for (;;) {
    if (!got) continue;
    const unsigned char a = address, c = command;
    got = 0;
    say(a), put(' '), say(c), put('\n');
    if (c & 1) {
      wait(20000), wait(20000);  // 40 ms of darkness first
      send(a, c + 1);
    }
  }
}
