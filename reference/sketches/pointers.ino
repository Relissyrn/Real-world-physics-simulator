// Pointers that move: over arrays, texts, tables in the flash, and the bytes of numbers.
const byte table[] PROGMEM = {10, 20, 30, 40, 50};
uint8_t buf[8] = {1, 2, 3, 4, 5, 6, 7, 8};
uint8_t* place = buf;
int16_t nums[4] = {-1, 200, 300, -400};

int sum(const uint8_t* p, size_t n) {
  int s = 0;
  while (n--) s += *p++;
  return s;
}
void fill(uint8_t* p, uint8_t* end, uint8_t x) {
  while (p != end) *p++ = x++;
}
void upper(char* s) {
  while (*s) {
    if (*s >= 'a' && *s <= 'z') *s -= 32;
    s++;
  }
}
uint8_t crc(uint8_t *data, uint8_t len) {
  uint8_t c = 0;
  for (; len; len--, data++) {
    c ^= *data;
    for (uint8_t i = 8; i; i--) c = (c & 1) ? (c >> 1) ^ 0x8C : c >> 1;
  }
  return c;
}
void copy(uint8_t* to, const uint8_t* from, int n) { while (n--) *to++ = *from++; }
size_t length(const char* s) {
  const char* p = s;
  while (*p) ++p;
  return p - s;
}
void hexdump(const void* mem, uint32_t len, uint8_t cols = 16) {
  const uint8_t* src = (const uint8_t*)mem;
  Serial.printf("[HEXDUMP] len: %d", (int)len);
  for (uint32_t i = 0; i < len; i++) {
    if (i % cols == 0) Serial.printf("\n[0x%02X] ", (int)i);
    Serial.printf("%02X ", *src);
    src++;
  }
  Serial.printf("\n");
}
struct Reader {
  const uint8_t* data;
  int at;
  Reader(const uint8_t* p) { data = p; at = 0; }
  int next() { return data[at++]; }
};

void setup() {
  Serial.begin(115200);
  Serial.println(sum(buf, 8));
  Serial.println(sum(buf + 2, 3));
  Serial.println(sum(&buf[4], 2));
  Serial.println(sum(table, 5));
  fill(buf + 1, buf + 1, 9);
  uint8_t* p = buf;
  uint8_t* end = buf + sizeof(buf);
  for (; p < end; p++) *p *= 2;
  for (int i = 0; i < 8; i++) { Serial.print(buf[i]); Serial.print(' '); }
  Serial.println();
  Serial.println((int)(p - buf));
  p = buf;
  p += 3;
  *p = 99;
  p[1] = 98;
  p -= 2;
  Serial.println(*p);
  Serial.println(buf[3] + buf[4]);
  Serial.println(*(p + 2));
  Serial.println(*++p);
  Serial.println(*p--);
  Serial.println(p[0]);
  char name[] = "hello there";
  upper(name);
  Serial.println(name);
  Serial.println(crc(buf, 8), HEX);
  uint8_t two[8] = {0};
  copy(two + 2, buf, 4);
  for (uint8_t b : two) Serial.printf("%d,", b);
  Serial.println();
  Serial.println((int)length("twelve chars"));
  hexdump(buf, 8, 4);
  place += 2;
  *place++ = 7;
  Serial.println(buf[2]);
  Serial.println((int)(place - buf));
  const byte* q = table;
  Serial.println(pgm_read_byte(q++));
  Serial.println(pgm_read_byte(q + 1));
  Serial.println(pgm_read_byte(table + 4));
  Serial.println(pgm_read_byte(&table[3]));
  uint8_t packet[8] = {0};
  *(uint32_t*)&packet[1] = 0x01020304;
  *(uint16_t*)(packet + 6) = 513;
  for (uint8_t b : packet) Serial.printf("%d ", b);
  Serial.println();
  Serial.println(*(uint16_t*)&packet[6]);
  float f = 1.5, g;
  memcpy(&packet[2], &f, 4);
  memcpy(&g, packet + 2, sizeof g);
  Serial.println(g);
  int16_t* n = nums;
  int least = 0;
  do {
    if (*n < least) least = *n;
  } while (++n < nums + 4);
  Serial.println(least);
  Reader r(buf + 2);
  Serial.println(r.next() * 100 + r.next());
  int a[] = {1, 2, 3, 4};
  int* walk = a;
  int s = 0;
  for (int i = 0; i < 4; i++) s += *walk++;
  walk = &a[1];
  *walk = 9;
  Serial.println(s * 1000 + walk[1] * 100 + a[1] + *(a + 1));
  p = nullptr;
  if (!p) Serial.println("nowhere");
  if (place == buf + 3) Serial.println("there");
  if (place != buf) Serial.println("moved");
  Serial.printf("%s\n", (uint8_t*)"bytes");
}
void loop() {}
