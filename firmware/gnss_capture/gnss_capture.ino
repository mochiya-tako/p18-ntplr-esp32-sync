// Receive-only commissioning sketch. No NTP server and no GNSS commands.
#include <Arduino.h>
#include <esp_timer.h>

// Proposed wiring; verify against the actual board before connecting.
constexpr int GNSS_RX = 2;  // LC76G TX -> Grove yellow
constexpr int PPS_PIN = 1;  // LC76G PPS -> Grove white
constexpr uint32_t BAUDS[] = {9600, 115200, 38400, 57600};
HardwareSerial gnss(1);
portMUX_TYPE ppsMux = portMUX_INITIALIZER_UNLOCKED;
volatile int64_t ppsUs = 0;
volatile uint32_t ppsCount = 0;
size_t baudIndex = 0;
uint32_t scanStarted = 0;
bool baudLocked = false;
char line[160];
size_t used = 0;
bool overflow = false;

void ARDUINO_ISR_ATTR onPps() {
  const int64_t now = esp_timer_get_time();
  portENTER_CRITICAL_ISR(&ppsMux);
  ppsUs = now;
  ++ppsCount;
  portEXIT_CRITICAL_ISR(&ppsMux);
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool validChecksum() {
  if (used < 5 || line[0] != '$' || line[used - 3] != '*') return false;
  const int high = hexDigit(line[used - 2]), low = hexDigit(line[used - 1]);
  if (high < 0 || low < 0) return false;
  uint8_t sum = 0;
  for (size_t i = 1; i < used - 3; ++i) sum ^= line[i];
  return sum == ((high << 4) | low);
}

void startBaud() {
  gnss.end();
  gnss.begin(BAUDS[baudIndex], SERIAL_8N1, GNSS_RX, -1);
  used = 0;
  overflow = false;
  scanStarted = millis();
  Serial.printf("BAUD,%lu\n", (unsigned long)BAUDS[baudIndex]);
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("BOOT,pj02-capture-0.1,receive-only,UTC_NOT_VALIDATED");
  pinMode(PPS_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(PPS_PIN), onPps, RISING);
  startBaud();
}

void loop() {
  static uint32_t reported = 0;
  uint32_t count;
  int64_t stamp;
  portENTER_CRITICAL(&ppsMux);
  count = ppsCount;
  stamp = ppsUs;
  portEXIT_CRITICAL(&ppsMux);
  if (count != reported) {
    Serial.printf("PPS,%lu,%lld,skipped=%lu\n", (unsigned long)count,
                  (long long)stamp, (unsigned long)(count - reported - 1));
    reported = count;
  }
  // Bound work so an incoming stream cannot starve diagnostics.
  for (int budget = 0; budget < 512 && gnss.available(); ++budget) {
    const char c = gnss.read();
    if (c == '$') { used = 0; overflow = false; }
    if (c == '\r') continue;
    if (c == '\n') {
      line[used] = 0;
      const bool valid = !overflow && validChecksum();
      if (valid) baudLocked = true;
      Serial.printf("NMEA,%lld,%d,%s\n", (long long)esp_timer_get_time(), valid, line);
      used = 0;
      overflow = false;
    } else if (used < sizeof(line) - 1) {
      line[used++] = c;
    } else { overflow = true; }
  }
  if (!baudLocked && millis() - scanStarted >= 5000) {
    baudIndex = (baudIndex + 1) % (sizeof(BAUDS) / sizeof(BAUDS[0]));
    startBaud();
  }
  delay(1);
}
