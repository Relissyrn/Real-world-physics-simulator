// The I²C unit and the SPI of an ATmega328P, which read a clock DS3231 and an A/D converter MCP3008 (chip select at pin 10, half of its supply at
// CH0) again and again. It says which readings went wrong: how many there have been until then, the status of the I²C unit, the hour, the year and
// the number from the converter; and a dot for every hundred that went well.
#include <avr/io.h>

static void put(char c) {
  while (!(UCSR0A & 1 << UDRE0)) {}
  UDR0 = c;
}
static void say(unsigned v) {
  for (unsigned d = 10000; d; d /= 10)
    if (v >= d || d == 1) put('0' + v / d % 10);
  put(' ');
}
static unsigned char bus(unsigned char what) {  // one thing on the bus, and what became of it
  TWCR = what | 1 << TWINT | 1 << TWEN;
  while (!(TWCR & 1 << TWINT)) {}
  return TWSR & 0xf8;
}
static unsigned char send(unsigned char byte) {
  TWDR = byte;
  return bus(0);
}
static unsigned char date[7];
static unsigned char read() {  // 0, or the first status that is not as it should be
  unsigned char s;
  if ((s = bus(1 << TWSTA)) != 0x08) return s;
  if ((s = send(0xd0)) != 0x18) return s;
  if ((s = send(0)) != 0x28) return s;
  if ((s = bus(1 << TWSTA)) != 0x10) return s;
  if ((s = send(0xd1)) != 0x40) return s;
  for (unsigned char k = 0; k < 7; k++) {
    if ((s = bus(k < 6 ? 1 << TWEA : 0)) != (k < 6 ? 0x50 : 0x58)) return s;
    date[k] = TWDR;
  }
  return 0;
}
static unsigned char swap(unsigned char b) {
  SPDR = b;
  while (!(SPSR & 1 << SPIF)) {}
  return SPDR;
}
static unsigned measure() {
  PORTB &= ~(1 << 2);
  swap(1);
  unsigned v = (swap(0x80) & 3) << 8;
  v |= swap(0);
  PORTB |= 1 << 2;
  return v;
}

int main() {
  UBRR0 = 16, UCSR0A = 1 << U2X0, UCSR0C = 3 << UCSZ00, UCSR0B = 1 << TXEN0;  // 115200 baud, or nearly
  TWBR = 72;                                                                  // 100 kHz
  PORTB |= 1 << 2, DDRB |= 1 << 2 | 1 << 3 | 1 << 5;
  SPCR = 1 << SPE | 1 << MSTR | 1 << SPR0;                                    // 1 MHz
  for (unsigned n = 1;; n++) {
    const unsigned char s = read();
    TWCR = 1 << TWINT | 1 << TWEN | 1 << TWSTO;
    while (TWCR & 1 << TWSTO) {}
    const unsigned v = measure();
    if (s || date[2] != 0x12 || date[6] != 0x26 || v < 510 || v > 513) say(n), say(s), say(date[2]), say(date[6]), say(v), put('\n');
    else if (n % 100 == 0) put('.');
  }
}
