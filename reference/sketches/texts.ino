// Texts of C and String: raw ones, those that are cut, found and put together, and numbers in them.
const char page[] PROGMEM = R"rawliteral(<html>
 "quoted" \n %STATE%</html>)rawliteral";
const char* two = R"(a"b)";

void callback(char* topic, byte* payload, unsigned int length) {
  payload[length] = '\0';
  Serial.println(String((char*)payload));
  String x;
  for (unsigned int i = 0; i < length; i++) x += (char)payload[i];
  Serial.println(String(topic) + x);
  if (strcmp(topic, "t") == 0) Serial.println(atoi((char*)payload));
}

void setup() {
  Serial.begin(115200);
  Serial.println(page);
  Serial.println(two);
  Serial.println((int)strlen(page));
  String s = R"=====(x)=====";
  Serial.println(s + "|");

  byte b[10] = "123";
  char t[] = "t";
  callback(t, b, 3);
  char out[50];
  snprintf(out, 50, "%s-%d-%.1f-%c-%lu-%x", t, 5, 2.55, 'x', 100000UL, 255);
  Serial.println(out);
  int n = sprintf(out, "%d", 7), h, m;
  sscanf("12:34", "%d:%d", &h, &m);
  Serial.println(n * 10000 + h * 60 + m);

  char row[] = "one,two,three";
  char* part = strtok(row, ",");
  while (part != NULL) {
    Serial.println(part);
    part = strtok(NULL, ",");
  }
  const char* pair = "key=value";
  const char* p = pair;
  while (*p && *p != '=') p++;
  p++;
  Serial.println(p);
  Serial.println((int)(p - pair));
  Serial.println(strchr(pair, '=') + 1);
  const char* w = strstr("GET /on HTTP", "/on");
  if (w) Serial.println(w);

  char line[40];
  char* at = line;
  at += sprintf(at, "a=%d", 5);
  at += sprintf(at, ", b=%d", 6);
  *at++ = '!';
  *at = 0;
  Serial.println(line);
  Serial.println((int)(at - line));
  const char* list = "10,20,30";
  int all = 0;
  char* rest;
  while (*list) {
    all += strtol(list, &rest, 10);
    list = *rest ? rest + 1 : rest;
  }
  Serial.println(all);
  char* room = (char*)malloc(10);
  strcpy(room, "heap");
  Serial.println(room);
  free(room);
  const char* names[] = {"a", "bb"};
  for (const char* name : names) Serial.println(name);
}
void loop() {}
