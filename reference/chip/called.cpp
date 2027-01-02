// The I²C of an ATmega328P from both sides, by its registers. With pin 2 at ground the chip is the one that calls, and it tries the
// other one out. Otherwise it is called: at 0x2A, at 0x2B too (that bit of its address is masked out), and with everybody. It keeps
// four bytes and refuses the fifth; '!' makes it forget that it was called, and after a message that begins with '#' it does not
// listen for 3 ms. Everything that the status register reports goes out of the serial port, with the byte where there is one.
#include <avr/io.h>
#include <util/delay_basic.h>

// ---- What is to be said waits here, so that the bus is not kept waiting for the serial port
static char          words[256];
static unsigned char wrote, said;
static bool          fresh = true;
static void talk() {  // one character, if the port is free
  if (said != wrote && (UCSR0A & 1 << UDRE0)) UDR0 = words[said++];
}
static void put(char c) { words[wrote++] = c; }
static void hex(unsigned char v) {
  put("0123456789ABCDEF"[v >> 4]), put("0123456789ABCDEF"[v & 15]);
}
static void tell(unsigned char status) {
  if (!fresh) put(' ');
  hex(status), fresh = false;
}
static void tell(unsigned char status, unsigned char byte) { tell(status), put('='), hex(byte); }
static void line() { put('\n'), fresh = true; }
static void pause() {  // 12 ms or so, and the serial port goes on
  for (unsigned k = 0; k < 2000; k++) talk(), _delay_loop_2(20);
}

// ---- The one that is called
static void called() {
  TWAR = 0x2a << 1 | 1 << TWGCE;                                   // its address, and it hears what is sent to everybody
  TWAMR = 1 << 1;                                                  // the lowest bit of the address does not count
  TWCR = 1 << TWEN | 1 << TWEA;
  unsigned char kept[4] = {'-', '-', '-', '-'}, count = 0, gone = 0;
  while (true) {
    talk();
    if (!(TWCR & 1 << TWINT)) continue;
    const unsigned char status = TWSR & 0xf8, byte = TWDR;
    unsigned char next = 1 << TWINT | 1 << TWEN | 1 << TWEA;
    bool deaf = false;
    switch (status) {
      case 0x60: case 0x70:                                        // called to listen: by its address, with everybody
        tell(status), count = 0;
        break;
      case 0x80: case 0x90:                                        // a byte has come, and it has acknowledged it
        tell(status, byte);
        if (count < 4) kept[count++] = byte;
        if (count == 4) next &= ~(1 << TWEA);                      // no room for another: that one will be refused
        if (byte == '!') next |= 1 << TWSTO, line();               // it forgets that it was called
        break;
      case 0x88: case 0x98:                                        // ... and it has refused this one
        tell(status, byte), line();
        break;
      case 0xa0:                                                   // the message is over
        tell(status), line();
        deaf = count && kept[0] == '#';
        break;
      case 0xa8: case 0xb8:                                        // called to answer; the other side wants more
        tell(status);
        if (status == 0xa8) gone = 0;
        TWDR = kept[gone++];
        if (gone == count || gone == 4) next &= ~(1 << TWEA);      // this is the last one that it has
        break;
      default:                                                     // C0: the other side has enough; C8: it has no more
        tell(status), line();
    }
    TWCR = next;
    if (deaf) {
      TWCR = 1 << TWEN;                                            // it is there, and answers to nothing
      _delay_loop_2(12000);                                        // 3 ms
      TWCR = 1 << TWEN | 1 << TWEA;
    }
  }
}

// ---- The one that calls
static unsigned char wait() {
  while (!(TWCR & 1 << TWINT)) talk();
  return TWSR & 0xf8;
}
static unsigned char begin(unsigned char address, bool reads) {
  TWCR = 1 << TWINT | 1 << TWSTA | 1 << TWEN;
  tell(wait());                                                    // 08: a start; 10: another one, without a stop before it
  TWDR = address << 1 | reads;
  TWCR = 1 << TWINT | 1 << TWEN;
  const unsigned char status = wait();
  tell(status);                                                    // 18 and 40: somebody is there; 20 and 48: nobody
  return status;
}
static void stop() {
  TWCR = 1 << TWINT | 1 << TWSTO | 1 << TWEN;
  while (TWCR & 1 << TWSTO) talk();
  line();
}
static void sends(unsigned char address, const char* text) {       // a message, as far as it is taken
  if (begin(address, false) != 0x18) return;
  for (; *text; text++) {
    TWDR = *text;
    TWCR = 1 << TWINT | 1 << TWEN;
    const unsigned char status = wait();
    tell(status);                                                  // 28: taken; 30: refused
    if (status != 0x28) break;
  }
}
static void reads(unsigned char address, unsigned char n) {
  if (begin(address, true) != 0x40) return;
  while (n--) {
    TWCR = 1 << TWINT | 1 << TWEN | (n ? 1 << TWEA : 0);
    const unsigned char status = wait();
    tell(status, TWDR);                                            // 50: and more, please; 58: that was the last one
  }
}
static void calls() {
  TWBR = 72;                                                       // 100,000 bits a second
  pause();
  sends(0x2a, "abc"), stop(), pause();
  reads(0x2b, 2), stop(), pause();                                 // fewer than it has
  reads(0x2a, 3), stop(), pause();                                 // just as many
  reads(0x2a, 5), stop(), pause();                                 // more: after the last one the wire stays high
  sends(0x2b, "123456"), stop(), pause();                          // the fifth is refused
  reads(0x2a, 6), stop(), pause();
  sends(0x00, "go"), stop(), pause();                              // to everybody
  sends(0x00, "12345"), stop(), pause();
  sends(0x2c, "x"), stop(), reads(0x2c, 1), stop(), pause();       // nobody lives there
  sends(0x2a, "a!bc"), stop(), pause();                            // it forgets the call in the middle
  sends(0x2a, "ok"), stop(), pause();
  sends(0x2a, "#"), stop();                                        // it turns deaf for a while ...
  sends(0x2a, "x"), stop(), sends(0x00, "x"), stop(), pause();
  sends(0x2a, "x"), stop(), pause();                               // ... and hears again
  sends(0x2b, "z"), reads(0x2b, 1), stop(), pause();               // a question and its answer without a stop between
  for (const char* end = "done\n"; *end; end++) put(*end);
  while (true) talk();
}

int main() {
  UBRR0 = 16, UCSR0A = 1 << U2X0, UCSR0C = 3 << UCSZ00, UCSR0B = 1 << TXEN0;  // 115200 baud, or nearly
  PORTD = 1 << 2;                                                  // its own resistor lifts pin 2, unless a wire holds it down
  _delay_loop_2(400);
  if (PIND & 1 << 2) called();
  calls();
}
