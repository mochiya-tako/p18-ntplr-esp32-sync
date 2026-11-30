#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp32-hal-rgb-led.h>
#include <esp_timer.h>
#include <esp_random.h>
#include "p18.h"
#include "status_web.h"
#if __has_include("config.local.h")
#include "config.local.h"
#else
#include "config.example.h"
#endif

#if __has_include("p18_config.local.h")
#include "p18_config.local.h"
#else
#include "p18_config.example.h"
#endif

static_assert(p18LeadUs >= 0 && p18LeadUs <= 100000, "P18 lead must be 0 to 100 ms");

static_assert(minRmcDelayUs >= 0 && minRmcDelayUs < maxRmcDelayUs &&
              maxRmcDelayUs < pj02::second, "Invalid RMC arrival window");
static_assert(utcAtPpsMinusRmcSeconds >= -1 && utcAtPpsMinusRmcSeconds <= 1, "Invalid UTC adjustment");

HardwareSerial gnss(1);
WiFiUDP udp;
pj02::Clock utcClock;
portMUX_TYPE edgeMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t seq = 0;
volatile int64_t edgeUs = 0;
uint32_t handled = 0;
bool listening = false;
IPAddress boundIp;
char sentence[160];
size_t used = 0;

void ARDUINO_ISR_ATTR ppsInterrupt() {
  const auto now = esp_timer_get_time();
  portENTER_CRITICAL_ISR(&edgeMux);
  edgeUs = now;
  ++seq;
  portEXIT_CRITICAL_ISR(&edgeMux);
}

void collectEdge() {
  portENTER_CRITICAL(&edgeMux);
  const auto number = seq;
  const auto us = edgeUs;
  portEXIT_CRITICAL(&edgeMux);
  if (number != handled) {
    utcClock.edge(number, us);
    handled = number;
  }
}

void collectRmc() {
  for (int i = 0; i < 1024 && gnss.available(); ++i) {
    const int c = gnss.read();
    if (c == '$') {
      used = 0;
      sentence[used++] = '$';
    } else if (used && c == '\n') {
      collectEdge();
      const auto now = esp_timer_get_time();
      sentence[used] = 0;
      if (used >= 7 && memcmp(sentence + 3, "RMC,", 4) == 0) {
        int64_t epoch;
        if (pj02::rmc(sentence, epoch)) {
          utcClock.sample(epoch, now, utcAtPpsMinusRmcSeconds, minRmcDelayUs, maxRmcDelayUs);
        } else {
          utcClock.reset();
        }
      }
      used = 0;
    } else if (used && c != '\r') {
      if (c < 32 || c > 126 || used == sizeof(sentence) - 1) { used = 0; utcClock.reset(); }
      else sentence[used++] = char(c);
    }
  }
}

const IPAddress p18Peer(p18ClientIp[0], p18ClientIp[1], p18ClientIp[2], p18ClientIp[3]);
const IPAddress upstreamPeer(p18UpstreamIp[0], p18UpstreamIp[1], p18UpstreamIp[2], p18UpstreamIp[3]);
WiFiUDP upstreamUdp;
pj02::UpstreamClock upstreamClock;
uint8_t upstreamNonce[8];
int64_t upstreamSent = 0;
int64_t nextUpstreamPoll = 0;
bool upstreamPending = false;
uint32_t ntpRequests = 0;
uint32_t p18Requests = 0;
uint32_t p18Replies = 0;
bool hasAlignSample = false;
int64_t lastAlignUs = 0;
pj02::StatusWeb statusWeb;
bool webAvailable = false;

struct PendingP18 {
  bool active;
  uint8_t request[48];
  uint16_t port;
  int64_t receivedMono;
  int64_t receivedUtc;
  int64_t targetUtc;
};
PendingP18 pendingP18{};

void resetP18Network() {
  upstreamUdp.stop();
  upstreamClock.reset();
  upstreamPending = false;
  nextUpstreamPoll = 0;
  pendingP18.active = false;
}

void pollUpstream() {
  if (!p18Enabled || !uint32_t(p18Peer) || !p18UseUpstream ||
      !uint32_t(upstreamPeer) || upstreamPeer == boundIp || upstreamPeer == p18Peer) return;
  const auto now = esp_timer_get_time();
  if (upstreamPending) {
    const int size = upstreamUdp.parsePacket();
    if (size > 0) {
      const auto received = esp_timer_get_time();
      uint8_t answer[48];
      const int got = upstreamUdp.read(answer, sizeof(answer));
      if (upstreamUdp.remoteIP() == upstreamPeer && upstreamUdp.remotePort() == 123 &&
          got == int(sizeof(answer))) {
        const bool ok = upstreamClock.update(answer, size, upstreamNonce, p18UpstreamIp,
                                             upstreamSent, received);
        nextUpstreamPoll = now + (ok ? 60 : 15) * pj02::second;
        upstreamPending = false;
        Serial.printf("UPSTREAM,%s,stratum=%u,rtt_us=%lld\n",
                      ok ? "synced" : "rejected", unsigned(answer[1]),
                      (long long)(received - upstreamSent));
      } else {
        Serial.printf("UPSTREAM,unexpected-reply,bytes=%d,port=%u\n",
                      size, unsigned(upstreamUdp.remotePort()));
      }
      while (upstreamUdp.available() > 0 && upstreamUdp.read() >= 0) {}
    }
    if (upstreamPending && now - upstreamSent > pj02::second) {
      upstreamPending = false;
      Serial.println("UPSTREAM,timeout");
    }
    return;
  }
  if (now < nextUpstreamPoll) return;
  nextUpstreamPoll = now + 15 * pj02::second;
  upstreamUdp.stop(); // Reopen with a fresh ephemeral port.
  if (!upstreamUdp.begin(uint16_t(0)) || !upstreamUdp.beginPacket(upstreamPeer, 123)) {
    Serial.println("UPSTREAM,socket-failed");
    return;
  }
  uint8_t request[48] = {0x23};
  pj02::put32(upstreamNonce, esp_random());
  pj02::put32(upstreamNonce + 4, esp_random() | 1);
  memcpy(request + 40, upstreamNonce, sizeof(upstreamNonce));
  upstreamUdp.write(request, sizeof(request));
  upstreamSent = esp_timer_get_time();
  upstreamPending = upstreamUdp.endPacket() != 0;
  if (!upstreamPending) Serial.println("UPSTREAM,send-failed");
}

bool p18Time(int64_t now, int64_t& utc, pj02::Reference& ref) {
  if (p18UseUpstream) return upstreamClock.at(now, utc, ref);
  return pairingConfirmed && pj02::gnssAt(utcClock, now, utc, ref);
}

void updateStatusLed() {
  enum class Status { Unset, WiFiWait, TimeWait, Upstream, Gnss };
  static Status shown = Status::Unset;
  static uint32_t lastCheck = 0;
  const auto nowMs = millis();
  if (shown != Status::Unset && nowMs - lastCheck < 100) return;
  lastCheck = nowMs;

  Status next = Status::WiFiWait;
  if (WiFi.status() == WL_CONNECTED) {
    next = Status::TimeWait;
    if (listening) {
      const auto now = esp_timer_get_time();
      int64_t utc;
      pj02::Reference ref;
      // With P18 enabled, show readiness for the configured P18 time source.
      if (p18Enabled && uint32_t(p18Peer) && p18UseUpstream) {
        if (upstreamClock.at(now, utc, ref)) next = Status::Upstream;
      } else if (pairingConfirmed && utcClock.at(now, utc)) {
        next = Status::Gnss;
      }
    }
  }
  if (next == shown) return;
  shown = next;
  constexpr uint8_t statusLedPin = 35; // ATOMS3 Lite onboard RGB LED.
  switch (next) {
    case Status::WiFiWait: rgbLedWrite(statusLedPin, 0, 0, 8); break;
    case Status::TimeWait: rgbLedWrite(statusLedPin, 10, 4, 0); break;
    case Status::Upstream: rgbLedWrite(statusLedPin, 0, 8, 0); break;
    case Status::Gnss: rgbLedWrite(statusLedPin, 0, 8, 8); break;
    case Status::Unset: break;
  }
}

void sendP18(const uint8_t* request, uint16_t port, int64_t rxMono, int64_t rxUtc,
             int64_t targetUtc, bool rxValid) {
  if (!udp.beginPacket(p18Peer, port)) return;
  const auto now = esp_timer_get_time();
  int64_t txUtc = 0;
  pj02::Reference ref;
  const bool valid = rxValid && p18Time(now, txUtc, ref) &&
                     llabs(txUtc - rxUtc - (now - rxMono)) <= 20000;
  if (targetUtc && pj02::p18Decision(valid, rxUtc, now - rxMono, txUtc, targetUtc) !=
                       pj02::P18Decision::Send) {
    Serial.println("P18,aligned,canceled-before-send");
    return;
  }
  uint8_t answer[48];
  if (!valid) {
    ref = pj02::Reference{};
    rxUtc = txUtc = 0;
  }
  if (!pj02::buildReply(request, answer, ref, rxUtc, txUtc)) return;
  udp.write(answer, sizeof(answer));
  const bool sent = udp.endPacket() != 0;
  if (sent) {
    ++p18Replies;
    if (targetUtc) {
      hasAlignSample = true;
      lastAlignUs = txUtc - targetUtc;
    }
  }
  Serial.printf("P18,%s,%s,rx_utc_us=%lld,tx_utc_us=%lld,goal_utc_us=%lld,stratum=%u\n",
                targetUtc ? "aligned" : "immediate", sent ? "sent" : "failed",
                (long long)rxUtc, (long long)txUtc, (long long)targetUtc, unsigned(ref.stratum));
}

void flushP18() {
  if (!pendingP18.active) return;
  const auto now = esp_timer_get_time();
  int64_t utc = 0;
  pj02::Reference ref;
  const bool valid = p18Time(now, utc, ref);
  const auto decision = pj02::p18Decision(valid, pendingP18.receivedUtc,
      now - pendingP18.receivedMono, utc, pendingP18.targetUtc);
  if (decision == pj02::P18Decision::Wait) return;
  if (decision == pj02::P18Decision::Cancel) {
    pendingP18.active = false;
    Serial.println("P18,aligned,canceled");
    return;
  }
  pendingP18.active = false;
  sendP18(pendingP18.request, pendingP18.port, pendingP18.receivedMono,
          pendingP18.receivedUtc, pendingP18.targetUtc, true);
}

void handleP18(const uint8_t* request, uint16_t port, int64_t rxMono) {
  if (!pj02::validRequest(request, 48, p18AllowZeroTransmit)) {
    Serial.println("P18,rejected,request-header");
    return;
  }
  int64_t utc = 0;
  pj02::Reference ref;
  const bool valid = p18Time(rxMono, utc, ref);
  if (!p18Align || !valid) {
    sendP18(request, port, rxMono, utc, 0, valid);
  } else if (!pendingP18.active) {
    memcpy(pendingP18.request, request, 48);
    pendingP18.port = port;
    pendingP18.receivedMono = rxMono;
    pendingP18.receivedUtc = utc;
    pendingP18.targetUtc = pj02::p18SendUtc(utc, p18LeadUs);
    pendingP18.active = true;
  }
}

void serveNtp() {
  static uint32_t lastBind = 0;
  if (WiFi.status() != WL_CONNECTED) {
    if (listening) {
      udp.stop();
      resetP18Network();
    }
    listening = false;
    return;
  }
  const auto localIp = WiFi.localIP();
  if (listening && localIp != boundIp) {
    udp.stop();
    resetP18Network();
    listening = false;
  }
  if (!listening) {
    const auto now = millis();
    if (now - lastBind < 1000) return;
    lastBind = now;
    boundIp = localIp;
    listening = uint32_t(boundIp) && udp.begin(boundIp, 123) != 0;
    if (listening) {
      Serial.printf("NTP,%s:123\n", localIp.toString().c_str());
      if (webAvailable) Serial.printf("WEB,http://%s/\n", localIp.toString().c_str());
    }
    return;
  }
  flushP18();
  pollUpstream();
  const int count = udp.parsePacket();
  if (count <= 0) return;
  const auto rx = esp_timer_get_time();
  const auto peer = udp.remoteIP();
  const auto port = udp.remotePort();
  const uint32_t mask = WiFi.subnetMask();
  uint8_t q[48], answer[48];
  const int got = udp.read(q, sizeof(q));
  if (count != got) while (udp.available() > 0 && udp.read() >= 0) {}
  ++ntpRequests;
  const bool isP18 = p18Enabled && uint32_t(p18Peer) && peer == p18Peer;
  if (isP18) {
    ++p18Requests;
    const unsigned flags = got > 0 ? q[0] : 0;
    Serial.printf("P18,rx,bytes=%d,version=%u,mode=%u,port=%u,zero_tx=%d\n",
                  count, (flags >> 3) & 7, flags & 7, unsigned(port),
                  got == int(sizeof(q)) && !pj02::hasStamp(q+40));
  } else if (p18Enabled && ntpRequests - p18Requests <= 8) {
    Serial.printf("NTP,other-peer,%s,bytes=%d\n", peer.toString().c_str(), count);
  }
  if (count != int(sizeof(q)) || got != count || !mask || !port ||
      (uint32_t(peer) & mask) != (uint32_t(boundIp) & mask)) return;
  if (isP18) {
    handleP18(q, port, rx);
    return;
  }
  if (!pj02::reply(q, sizeof(q), answer, utcClock, rx, esp_timer_get_time(), pairingConfirmed)) return;
  if (udp.beginPacket(peer, port)) {
    udp.write(answer, sizeof(answer));
    udp.endPacket();
  }
}

void publishWebStatus() {
  static uint32_t lastPublish = 0;
  if (!webAvailable || millis() - lastPublish < 500) return;
  lastPublish = millis();
  const auto now = esp_timer_get_time();
  int64_t utc;
  pj02::Reference p18Ref;
  pj02::WebStatus status;
  status.ip = WiFi.status() == WL_CONNECTED ? uint32_t(WiFi.localIP()) : 0;
  status.peer = uint32_t(p18Peer);
  status.upstream = uint32_t(upstreamPeer);
  status.requests = ntpRequests;
  status.p18Requests = p18Requests;
  status.p18Replies = p18Replies;
  status.uptimeSeconds = now / pj02::second;
  status.lastAlignUs = lastAlignUs;
  status.listening = listening;
  status.p18Enabled = p18Enabled;
  status.aligned = p18Align;
  status.useUpstream = p18UseUpstream;
  status.p18Ready = listening && p18Enabled && p18Time(now, utc, p18Ref);
  status.gnssReady = pairingConfirmed && utcClock.at(now, utc);
  status.hasAlignSample = hasAlignSample;
  statusWeb.publish(status);
}

void setup() {
  Serial.begin(115200);
  updateStatusLed();
  pinMode(ppsPin, INPUT);
  attachInterrupt(digitalPinToInterrupt(ppsPin), ppsInterrupt, RISING);
  gnss.setRxBufferSize(2048);
  gnss.begin(gnssBaud, SERIAL_8N1, gnssRx, -1);
  if (wifiSsid[0]) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);
    WiFi.begin(wifiSsid, wifiPassword);
    webAvailable = statusWeb.start();
    if (!webAvailable) Serial.println("WEB,start-failed");
  }
  Serial.printf("BOOT,pj02-ntp-0.2.3,pairing_confirmed=%d,p18=%d,source=%s,aligned=%d\n",
                pairingConfirmed, p18Enabled, p18UseUpstream ? "upstream" : "GNSS", p18Align);
  if (p18Enabled)
    Serial.printf("P18,config,peer=%s,upstream=%s,allow_zero_tx=%d\n",
                  p18Peer.toString().c_str(), upstreamPeer.toString().c_str(), p18AllowZeroTransmit);
}

void loop() {
  collectEdge();
  collectRmc();
  collectEdge();
  serveNtp();
  updateStatusLed();
  publishWebStatus();
  static uint32_t lastLog = 0;
  if (millis() - lastLog >= 5000) {
    lastLog = millis();
    int64_t us;
    const bool candidate = utcClock.at(esp_timer_get_time(), us);
    Serial.printf("STATE,%s,pps=%lu,candidate_utc_us=%lld\n",
                  pairingConfirmed && candidate ? "SYNC" : "UNSYNC",
                  (unsigned long)handled, candidate ? (long long)us : 0LL);
    if (p18Enabled) {
      pj02::Reference ref;
      const bool synced = p18Time(esp_timer_get_time(), us, ref);
      Serial.printf("P18,state,%s,udp_rx=%lu,p18_rx=%lu,stratum=%u\n",
                    synced ? "SYNC" : "UNSYNC", (unsigned long)ntpRequests,
                    (unsigned long)p18Requests, unsigned(ref.stratum));
    }
  }
  delay(1);
}
