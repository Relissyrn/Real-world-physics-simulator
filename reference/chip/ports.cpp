// What works beside the processor of an ATmega328P, each part by its registers. Wires: 3 to 8, 4 to 2, 11 to 12, a button at 5, 3.75 V at A0, a memory on the bus.
#include <avr/interrupt.h>
#include <avr/io.h>

volatile unsigned      ms, ticked, edges[3], converted;
volatile unsigned char queue[64], head, tail, heard[8], many, falls, turns, seen;

ISR(TIMER0_COMPA_vect) { ms++, ticked = TCNT1; }
ISR(TIMER1_CAPT_vect) {
  if (seen < 3) edges[seen++] = ICR1;
  TCCR1B ^= 1 << ICES1;
}
ISR(ADC_vect) { converted = ADC; }
ISR(INT0_vect) { falls++; }
ISR(PCINT2_vect) { turns++; }
ISR(USART_RX_vect) { heard[many++ & 7] = UDR0; }
ISR(USART_UDRE_vect) {
  if (head == tail) UCSR0B &= ~(1 << UDRIE0);
  else UDR0 = queue[tail++ & 63];
}

static void put(char c) {
  while ((unsigned char)(head - tail) > 62) {}
  queue[head & 63] = c, head++;
  UCSR0B |= 1 << UDRIE0;
}
static void say(const char* name, unsigned v) {
  while (*name) put(*name++);
  put(' ');
  for (unsigned d = 10000; d; d /= 10)
    if (v >= d || d == 1) put('0' + v / d % 10);
  put('\n');
}
static unsigned char memory(unsigned at, bool write, unsigned char v = 0) {  // a byte of the EEPROM
  while (EECR & 1 << EEPE) {}
  EEAR = at;
  if (!write) return EECR |= 1 << EERE, EEDR;
  EEDR = v;
  cli();
  EECR |= 1 << EEMPE;
  EECR |= 1 << EEPE;
  sei();
  return v;
}
static unsigned char bus(unsigned char what) {  // one thing on the I2C bus, and what became of it
  TWCR = what | 1 << TWINT | 1 << TWEN;
  while (!(TWCR & 1 << TWINT)) {}
  return TWSR & 0xf8;
}
static unsigned char over(unsigned char v) { return TWDR = v, bus(0); }
static void stop() { TWCR = 1 << TWINT | 1 << TWEN | 1 << TWSTO; while (TWCR & 1 << TWSTO) {} }
static void nap(unsigned char mode) { SMCR = mode | 1; __asm__("sleep"); SMCR = 0; }

int main() {
  UBRR0 = 16, UCSR0A = 1 << U2X0, UCSR0C = 3 << UCSZ00, UCSR0B = 1 << TXEN0 | 1 << RXEN0 | 1 << RXCIE0;  // 115200 baud, or nearly
  TCCR0A = 1 << WGM01, TCCR0B = 3, OCR0A = 249, TIMSK0 = 1 << OCIE0A;  // a thousand times a second
  TCCR1B = 1;                                                           // every cycle
  sei();
  if (memory(5, false) != 255) {                                        // it was here before: see the end
    say("again", memory(5, false));
    unsigned char had = many;                                           // what is typed comes back
    while (many == had) {}
    say("heard", heard[had & 7]);
    PORTD |= 1 << 5;
    while (UCSR0B & 1 << UDRIE0) {}
    PCMSK2 = 1 << PCINT21, PCIFR = 1 << PCIF2, PCICR = 1 << PCIE2;
    unsigned before = ms;
    nap(1 << SM1);                                                      // all clocks stand still until the button is pressed
    say("woken", turns), say("ms", ms - before);
    while (true) nap(0);
  }
  unsigned a = ms, t;                                                   // timer 0 against timer 1
  while (ms == a) {}
  t = ticked, a = ms;
  while (ms == a) {}
  say("tick", ticked - t);

  DDRD |= 1 << 3 | 1 << 4, OCR2B = 63;                                  // timer 2 makes pulses, and timer 1 catches their edges
  TCCR2A = 1 << COM2B1 | 3, TCCR2B = 2;
  TCCR1B |= 1 << ICES1, TIFR1 = 1 << ICF1, TIMSK1 = 1 << ICIE1;
  while (seen < 3) {}
  TIMSK1 = 0, TCCR2A = 0;
  say("high", edges[1] - edges[0]), say("period", edges[2] - edges[0]);

  ADMUX = 1 << REFS0, ADCSRA = 1 << ADEN | 1 << ADSC | 1 << ADIE | 7;   // the first conversion takes 25 ticks of 128 cycles, the others 13
  converted = 2000;
  while (converted > 1023) {}
  converted = 2000, t = TCNT1, ADCSRA |= 1 << ADSC;
  while (converted > 1023) {}
  t = TCNT1 - t;
  say("adc", converted), say("ticks", (t + 64) / 128);
  ADMUX = 1 << REFS0 | 14, converted = 2000;                            // its own 1.1 V
  for (a = ms; ms - a < 2;) {}
  ADCSRA |= 1 << ADSC;
  while (converted > 1023) {}
  say("bandgap", converted);

  DDRB |= 1 << 2 | 1 << 3 | 1 << 5, SPCR = 1 << SPE | 1 << MSTR | 1 << SPR0;  // SPI, with its own answer
  t = TCNT1, SPDR = 0xa5;
  while (!(SPSR & 1 << SPIF)) {}
  t = TCNT1 - t;
  say("spi", SPDR), say("cycles", t / 16);

  TWBR = 72;                                                            // I2C at 100 kHz
  say("start", bus(1 << TWSTA)), say("nobody", over(0x20 << 1)), stop();
  bus(1 << TWSTA), say("there", over(0x50 << 1)), over(1), over(0x23), over(0x5a), say("taken", over(0xc3)), stop();
  while (bus(1 << TWSTA), over(0x50 << 1) != 0x18) stop();              // it is busy with writing
  over(1), over(0x23), say("restart", bus(1 << TWSTA)), over(0x50 << 1 | 1);
  bus(1 << TWEA), say("first", TWDR), bus(0), say("second", TWDR), say("last", TWSR & 0xf8), stop();

  EICRA = 1 << ISC01, EIMSK = 1;                                        // falling edges
  for (unsigned char k = 0; k < 10; k++) {
    PIND = 1 << 4;                                                      // (it turns the pin over)
    for (volatile unsigned char w = 0; w < 50; w++) {}
  }
  say("falls", falls);

  memory(5, true, 77);
  a = ms;
  while (EECR & 1 << EEPE) {}
  say("wrote", memory(5, false));
  say("ms", ms - a);
  while (UCSR0B & 1 << UDRIE0) {}
  WDTCSR = 1 << WDCE | 1 << WDE, WDTCSR = 1 << WDE;                     // the watchdog: in 16 ms it starts everything anew
  while (true) {}
}
