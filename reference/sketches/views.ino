// The same memory seen in several ways: bytes of structs and numbers that are read and written through pointers.
#include <Arduino.h>

struct Config {
  uint8_t id;
  float gain;
  int16_t at[3];
};
struct Packet {
  uint8_t start;
  uint16_t length;
  int32_t value;
  uint8_t sum;
} __attribute__((packed));
struct Track {
  Config first;
  uint32_t last;
};
byte store[64];

void hexed(const uint8_t* b, int n) {
  for (int i = 0; i < n; i++) {
    if (b[i] < 16) Serial.print('0');
    Serial.print(b[i], HEX);
  }
  Serial.println();
}
void fill(byte* to, int n) {
  for (int i = 0; i < n; i++) to[i] = i + 1;
}
int sum(const uint8_t* b, size_t n) {
  int s = 0;
  while (n--) s += *b++;
  return s;
}
template <class T> int writeAnything(int at, const T& value) {
  const byte* p = (const byte*)(const void*)&value;
  unsigned int i;
  for (i = 0; i < sizeof(value); i++) store[at++] = *p++;
  return i;
}
template <class T> int readAnything(int at, T& value) {
  byte* p = (byte*)(void*)&value;
  unsigned int i;
  for (i = 0; i < sizeof(value); i++) *p++ = store[at++];
  return i;
}
void scaled(void* what, int n) {
  float* f = (float*)what;
  for (int i = 0; i < n; i++) f[i] *= 2;
}
uint8_t checked(const Packet& p) {
  const uint8_t* b = (const uint8_t*)&p;
  uint8_t s = 0;
  for (unsigned i = 0; i < sizeof(Packet) - 1; i++) s ^= b[i];
  return s;
}

void setup() {
  Serial.begin(9600);
  Config c = {1, 2.5f, {3, 4, 5}};
  memset(&c, 0, sizeof(c));
  c.id = 1, c.gain = 2.5f, c.at[0] = 3, c.at[1] = 4, c.at[2] = -5;
  Serial.println(writeAnything(0, c));
  hexed(store, 14);
  Config d;
  Serial.println(readAnything(0, d));
  Serial.print(d.id), Serial.print(' '), Serial.print(d.gain), Serial.print(' '), Serial.print(d.at[0]), Serial.print(' '), Serial.println(d.at[2]);
  float x = 1.1f, y = -1;
  writeAnything(20, x);
  memset(&y, 0xFF, sizeof(y));
  readAnything(20, y);
  Serial.println(y, 4);

  fill((byte*)&d, sizeof(d));
  Serial.print(d.id), Serial.print(' '), Serial.print(d.at[0], HEX), Serial.print(' '), Serial.println(d.at[2], HEX);
  uint8_t* p = (uint8_t*)&d;
  p[8] = 7, p[9] = 0;
  Serial.println(d.at[0]);
  d.at[1] = 0x1234;
  Serial.println(p[10], HEX);
  p[10]++, p[11] <<= 1;
  Serial.println(d.at[1], HEX);

  uint32_t n = 0;
  byte* q = (byte*)&n;
  q[1] = 1;
  Serial.println(n);
  *q = 5;
  Serial.println(n);
  n = 0xA1B2C3D4;
  for (int i = 3; i >= 0; i--) Serial.print(q[i], HEX);
  Serial.println();
  long big = 0x01020304;
  Serial.println(((byte*)&big)[1]);
  uint16_t* halves = (uint16_t*)&big;
  halves[1] = 0xFFFF;
  Serial.println(big);

  Packet m = {0xAA, 5, -2, 0};
  m.sum = checked(m);
  Serial.println(m.sum, HEX);
  uint8_t* b = (uint8_t*)&m;
  b[sizeof(m) - 1] = 0x55;
  Serial.println(m.sum, HEX);
  for (uint8_t* k = b; k < b + 3; k++) *k = 0x11;
  Serial.println(m.length, HEX);
  Serial.println(sum(b, sizeof(m)));

  float some[3] = {1, 2, 3};
  scaled(some, 3);
  Serial.println(some[0] + some[1] + some[2]);
  byte* raw = (byte*)some;
  raw[3] = 0xC0;
  Serial.println(some[0]);
  some[1] = 1;
  hexed(raw + 4, 4);
  uint8_t bytes[8] = {0, 0, 0x80, 0x3F, 0, 0, 0, 0x40};
  float* floats = (float*)bytes;
  Serial.println(floats[0] + floats[1]);
  floats[1] = -2;
  hexed(bytes, 8);
  bytes[3] = 0xBF;
  Serial.println(floats[0]);
  Serial.println(*(float*)&bytes[4]);
  *(uint16_t*)&bytes[4] = 0xBEEF;
  hexed(bytes, 8);

  byte* g = (byte*)&c.gain;
  g[3] = 0x41;
  Serial.println(c.gain);
  Track t = {c, 0xDEADBEEF};
  byte* all = (byte*)&t;
  Serial.print(all[sizeof(t) - 1], HEX), Serial.print(' '), Serial.println(all[7], HEX);
  Config* inside = &t.first;
  ((byte*)inside)[0] = 99;
  Serial.println(t.first.id);
  int16_t table[4] = {1, 2, 3, 4};
  memcpy((byte*)table + 2, (const byte*)&big, 4);
  Serial.print(table[0]), Serial.print(' '), Serial.print(table[1]), Serial.print(' '), Serial.print(table[2]), Serial.print(' '), Serial.println(table[3]);
  Packet got;
  memcpy(&got, b, sizeof(got));
  Serial.println(memcmp(&got, &m, sizeof(m)));
  ((Packet*)store)->value = 77;
  Serial.println(store[3]);
}
void loop() {}
