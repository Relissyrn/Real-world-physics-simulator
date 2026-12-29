// Texts that are cut to pieces in their own place: strtok(), strchr() and the zeros that programs write there.
#include <string.h>

char order[] = "1:90&2:80&3:180";
char line[64];

// What stands before the '=' and behind it: the text itself is cut in two.
char* valueOf(char* pair) {
  char* eq = strchr(pair, '=');
  if (eq == NULL) return NULL;
  *eq = '\0';
  return eq + 1;
}

void trim(char* s) {
  char* end = s + strlen(s) - 1;
  while (end >= s && isspace(*end)) *end-- = '\0';
}

void setup() {
  Serial.begin(115200);
  char* command = strtok(order, "&");
  while (command != 0) {
    char* separator = strchr(command, ':');
    if (separator != 0) {
      *separator = 0;
      int servo = atoi(command);
      ++separator;
      int position = atoi(separator);
      Serial.print(command);
      Serial.print(" -> ");
      Serial.print(servo * 1000 + position);
      Serial.print("; ");
    }
    command = strtok(0, "&");
  }
  Serial.println();
  Serial.println(order);

  strcpy(line, "speed=20;turn=-5;name;kp=0.25");
  char *rest, *part = strtok_r(line, ";", &rest);
  while (part) {
    char* v = valueOf(part);
    Serial.print(part);
    Serial.print(' ');
    Serial.println(v ? v : "nothing");
    part = strtok_r(NULL, ";", &rest);
  }

  strcpy(line, "GET /led?on=1 HTTP/1.1");
  char* path = strchr(line, ' ') + 1;
  char* end = strchr(path, ' ');
  *end = 0;
  char* query = strchr(path, '?');
  if (query) *query++ = 0;
  Serial.println(path);
  Serial.println(query);
  Serial.println(strlen(line));

  strcpy(line, "  12.5 C  \r\n");
  trim(line);
  Serial.print('[');
  Serial.print(line);
  Serial.println(']');

  strcpy(line, "/logs/2026/data.csv");
  char* dot = strrchr(line, '.');
  strcpy(dot, ".txt");
  Serial.println(line);
  char* name = strrchr(line, '/') + 1;
  Serial.println(name);
  Serial.println(name - line);
  name[0] = toupper(name[0]);
  Serial.println(line);

  char* found = strstr(line, "2026");
  if (found != NULL) {
    memcpy(found, "2027", 4);
    Serial.println(found - line);
  }
  Serial.println(line);
  for (char* p = strchr(line, '/'); p != NULL; p = strchr(p + 1, '/')) *p = '-';
  Serial.println(line);

  strcpy(line, "a,b;c d");
  char* q = strpbrk(line, ",; ");
  while (q) {
    *q = '_';
    q = strpbrk(q, ",; ");
  }
  Serial.println(line);
  Serial.println(strspn(line, "abc_"));
  Serial.println(strcspn(line, "c"));

  int numbers[4], n = 0;
  strcpy(line, "3 1 4 1");
  for (char* p = strtok(line, " "); p; p = strtok(NULL, " ")) numbers[n++] = atoi(p);
  Serial.println(numbers[0] * 1000 + numbers[1] * 100 + numbers[2] * 10 + numbers[3]);

  strcpy(line, "one two three");
  char* words[4];
  n = 0;
  for (char* p = strtok(line, " "); p && n < 4; p = strtok(NULL, " ")) words[n++] = p;
  for (int i = n - 1; i >= 0; i--) {
    Serial.print(words[i]);
    Serial.print(i ? ' ' : '\n');
  }
  words[1][0] = 'T';
  Serial.println(words[1]);

  const char* csv = "10,20,30";
  int sum = 0;
  for (const char* p = csv; p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL) sum += atoi(p);
  Serial.println(sum);
}

void loop() {}
