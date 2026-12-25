#include "ST7305_U8g2.h"

static ST7305_U8g2 lcd(11, 12, 5, 40, 41);
static U8G2 *screen;
static char line[64];
static size_t used;
static bool invalid;

static void draw(const char *message, const char *status) {
  screen->clearBuffer();
  screen->setDrawColor(1);
  screen->setFont(u8g2_font_8x13B_tf);
  screen->drawStr(16, 27, "RDK X5  /  USB SERIAL");
  screen->drawStr(312, 27, "LINK 1.0");
  screen->drawHLine(16, 42, 368);
  screen->setFont(u8g2_font_10x20_tf);
  screen->drawStr(16, 147, ">");
  screen->drawStr(36, 147, message);
  screen->drawBox(36 + screen->getStrWidth(message), 151, 9, 2);
  screen->drawHLine(16, 254, 368);
  screen->setFont(u8g2_font_8x13_tf);
  screen->drawStr(16, 280, status);
  screen->drawStr(296, 280, "400 x 300");
  screen->sendBuffer();
}

static void handleLine() {
  if (!invalid && !strcmp(line, "PING")) {
    Serial.println("X5LINK 1.0");
    return;
  }
  // SHOW <decimal sequence> <1..33 printable ASCII bytes>
  if (!invalid && !strncmp(line, "SHOW ", 5)) {
    char *seq = line + 5;
    size_t digits = strspn(seq, "0123456789");
    if (digits && digits <= 9 && seq[digits] == ' ') {
      seq[digits] = 0;
      const char *msg = seq + digits + 1;
      if (*msg && strlen(msg) <= 33) {
        char status[32];
        snprintf(status, sizeof(status), "RX  /  %s", seq);
        uint32_t start = micros();
        draw(msg, status);
        Serial.printf("ACK %s %lu %s\r\n", seq, (unsigned long)(micros()-start), msg);
        return;
      }
    }
  }
  Serial.println("ERR FORMAT");
}

void setup() {
  Serial.begin(115200);
  lcd.begin(0, U8G2_R1);
  screen = lcd.getU8g2();
  draw("Waiting for X5", "USB CDC");
}

void loop() {
  while (Serial.available()) {
    int c = Serial.read();
    if (c == '\n') {
      line[used] = 0;
      handleLine();
      used = 0;
      invalid = false;
    } else if (c != '\r') {
      if (c < 32 || c > 126 || used >= sizeof(line)-1) invalid = true;
      else line[used++] = (char)c;
    }
  }
  delay(1);
}
