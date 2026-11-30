#pragma once
#include "core.h"

namespace pj02 {

// Interpret the wire seconds in [2020-01-01, 2020-01-01 plus one NTP era), covering the 2036 wrap.
inline int64_t upstreamTimestamp(const uint8_t* p) {
  constexpr uint64_t start = 3786825600ULL;
  uint64_t seconds = get32(p);
  if (seconds < start) seconds += uint64_t(1) << 32;
  return int64_t(seconds - 2208988800ULL) * second +
         int64_t((uint64_t(get32(p+4)) * second + 0x80000000ULL) >> 32);
}

inline uint32_t fixedSeconds(int64_t us) {
  return uint32_t((uint64_t(us) * 65536 + second - 1) / second);
}

class UpstreamClock {
 public:
  void reset() { valid_ = false; }

  bool update(const uint8_t* packet, size_t size, const uint8_t* nonce,
              const uint8_t* serverIp, int64_t sent, int64_t received) {
    if (size < 48 || (packet[0] & 7) != 4 || (packet[0] & 0x38) != 0x20 ||
        packet[0] >> 6 == 3 || packet[1] < 1 || packet[1] > 14 ||
        memcmp(packet+24, nonce, 8) || !hasStamp(packet+32) || !hasStamp(packet+40))
      return false;
    const int64_t t2 = upstreamTimestamp(packet+32);
    const int64_t t3 = upstreamTimestamp(packet+40);
    const int64_t elapsed = received - sent;
    const int64_t processing = t3 - t2;
    if (elapsed < 0 || elapsed > 250000 || processing < 0 || processing > elapsed)
      return false;
    const auto rtt = elapsed - processing;
    const uint32_t rootDelay = get32(packet+4);
    const uint32_t dispersion = get32(packet+8);
    if (dispersion > 65536 || (rootDelay < 0x80000000U && rootDelay > 65536))
      return false;
    utc_ = t3 + rtt / 2;
    mono_ = received;
    ref_.utcUs = utc_;
    ref_.stratum = packet[1] + 1;
    ref_.leap = packet[0] >> 6;
    ref_.delay = (rootDelay < 0x80000000U ? rootDelay : 0) + fixedSeconds(rtt);
    ref_.dispersion = dispersion + fixedSeconds(1000);
    memcpy(ref_.id, serverIp, 4);
    valid_ = true;
    return true;
  }

  bool at(int64_t now, int64_t& utc, Reference& ref) const {
    const auto age = now - mono_;
    if (!valid_ || age < 0 || age > 180 * second) return false;
    utc = utc_ + age;
    ref = ref_;
    ref.dispersion += fixedSeconds(age / 10000); // provisional 100 ppm
    return true;
  }

 private:
  bool valid_ = false;
  int64_t utc_ = 0, mono_ = 0;
  Reference ref_;
};

inline int64_t p18SendUtc(int64_t receivedUtc, int64_t leadUs) {
  auto target = (receivedUtc / second + 1) * second - leadUs;
  if (target < receivedUtc + 3000) target += second;
  return target;
}
enum class P18Decision { Wait, Send, Cancel };

inline P18Decision p18Decision(bool valid, int64_t receivedUtc, int64_t elapsed,
                              int64_t utc, int64_t targetUtc) {
  if (!valid || elapsed < 0 || elapsed > 1050000) return P18Decision::Cancel;
  const int64_t clockChange = utc - receivedUtc - elapsed;
  if (clockChange < -20000 || clockChange > 20000 || utc > targetUtc + 10000)
    return P18Decision::Cancel;
  return utc < targetUtc ? P18Decision::Wait : P18Decision::Send;
}
}  // namespace pj02
