#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace pj02 {
constexpr int64_t second = 1000000;

inline int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : -1; }
inline int hex(char c) {
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return digit(c);
}
inline bool pair(const char* s, int& out) {
  if (digit(s[0]) < 0 || digit(s[1]) < 0) return false;
  out = digit(s[0]) * 10 + digit(s[1]);
  return true;
}
inline bool leapYear(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }
inline int daysIn(int y, int m) {
  const int d[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  return d[m - 1] + (m == 2 && leapYear(y));
}

// RMC only; valid status A, checksum, Gregorian date, whole-second UTC.
inline bool rmc(const char* s, int64_t& unixSeconds) {
  size_t len = strlen(s);
  if (len < 12 || s[0] != '$' || s[6] != ',' || memcmp(s + 3, "RMC", 3) ||
      s[1] < 'A' || s[1] > 'Z' || s[2] < 'A' || s[2] > 'Z') return false;
  const char* end = s + len - 3;
  if (*end != '*' || hex(end[1]) < 0 || hex(end[2]) < 0) return false;
  unsigned sum = 0;
  for (auto p = s + 1; p < end; ++p) sum ^= static_cast<unsigned char>(*p);
  if (sum != unsigned(hex(end[1]) * 16 + hex(end[2]))) return false;
  const char* fields[9];
  size_t sizes[9];
  auto p = s + 7;
  for (unsigned i = 0; i < 9; ++i) {
    fields[i] = p;
    while (p < end && *p != ',') ++p;
    sizes[i] = p - fields[i];
    if (i < 8) { if (p == end) return false; ++p; }
  }
  auto t = fields[0];
  auto d = fields[8];
  int hh, mm, ss, dd, month, yy;
  if (sizes[0] < 6 || (sizes[0] == 7) || sizes[1] != 1 || fields[1][0] != 'A' ||
      sizes[8] != 6 || !pair(t, hh) || !pair(t+2, mm) || !pair(t+4, ss) ||
      !pair(d, dd) || !pair(d+2, month) || !pair(d+4, yy)) return false;
  if (sizes[0] > 6) {
    if (t[6] != '.') return false;
    for (size_t i = 7; i < sizes[0]; ++i) if (t[i] != '0') return false;
  }
  const int year = 2000 + yy;
  if (hh > 23 || mm > 59 || ss > 59 || month < 1 || month > 12 ||
      dd < 1 || dd > daysIn(year, month)) return false;
  int days = 0;
  for (int y = 1970; y < year; ++y) days += 365 + leapYear(y);
  for (int m = 1; m < month; ++m) days += daysIn(year, m);
  unixSeconds = int64_t(days + dd - 1)*86400 + hh*3600 + mm*60 + ss;
  return true;
}

class Clock {
 public:
  static constexpr int64_t maxAge = 1500000;
  void reset() { run_ = 0; }
  void edge(uint32_t seq, int64_t us) {
    if (edgeSeen_ && (seq != seq_ + 1 || !goodPeriod(us - edge_))) reset();
    edgeSeen_ = true;
    seq_ = seq;
    edge_ = us;
  }
  bool sample(int64_t utc, int64_t received, int adjustment, int64_t minDelay, int64_t maxDelay) {
    const auto age = received - edge_;
    if (!edgeSeen_ || age < minDelay || age > maxDelay || age < 0 || age >= second) {
      reset();
      return false;
    }
    utc += adjustment;
    if (run_ && seq_ == pairedSeq_) {
      if (utc != utc_) reset();
      return false;
    }
    if (run_ && (utc != utc_ + 1 || seq_ != pairedSeq_ + 1 || !goodPeriod(edge_ - anchor_))) {
      reset(); // This sample may seed acquisition, never an immediate jump.
    }
    utc_ = utc;
    anchor_ = edge_;
    pairedSeq_ = seq_;
    if (run_ < 3) ++run_;
    return true;
  }
  bool at(int64_t now, int64_t& utcUs) const {
    if (run_ < 3 || now < anchor_ || now - anchor_ > maxAge) return false;
    utcUs = utc_ * second + (now - anchor_);
    return true;
  }
  int64_t reference() const { return utc_ * second; }
 private:
  static bool goodPeriod(int64_t us) { return us >= 990000 && us <= 1010000; }
  bool edgeSeen_ = false;
  unsigned run_ = 0;
  uint32_t seq_ = 0, pairedSeq_ = 0;
  int64_t edge_ = 0, anchor_ = 0, utc_ = 0;
};

inline void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (24 - 8*i));
}
inline void stamp(uint8_t* p, int64_t us) {
  put32(p, uint32_t(us / second + 2208988800LL));
  put32(p+4, uint32_t((uint64_t(us % second) << 32) / second));
}
inline uint32_t get32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
inline bool hasStamp(const uint8_t* p) { return get32(p) || get32(p+4); }
inline bool validRequest(const uint8_t* q, size_t size, bool allowZero = false) {
  if (size != 48 || (q[0] & 7) != 3) return false;
  const auto version = (q[0] >> 3) & 7;
  return (version == 3 || version == 4) && (allowZero || hasStamp(q+40));
}

struct Reference {
  uint8_t stratum = 16;
  uint8_t leap = 3;
  uint32_t delay = 0;
  uint32_t dispersion = 65536;
  uint8_t id[4] = {'I', 'N', 'I', 'T'};
  int64_t utcUs = 0;
};

inline bool buildReply(const uint8_t* q, uint8_t* out, const Reference& ref,
                       int64_t rxUtc, int64_t txUtc) {
  if (txUtc < rxUtc) return false;
  const bool locked = ref.stratum < 16;
  memset(out, 0, 48);
  out[0] = uint8_t((ref.leap << 6) | (q[0] & 0x38) | 4);
  out[1] = ref.stratum;
  out[2] = q[2];
  out[3] = uint8_t(-10);
  put32(out+4, ref.delay);
  put32(out+8, ref.dispersion);
  memcpy(out+12, ref.id, 4);
  memcpy(out+24, q+40, 8);
  if (locked) { stamp(out+16, ref.utcUs); stamp(out+32, rxUtc); stamp(out+40, txUtc); }
  return true;
}

inline bool gnssAt(const Clock& clock, int64_t now, int64_t& utc, Reference& ref) {
  if (!clock.at(now, utc)) return false;
  ref.stratum = 1;
  ref.leap = 0;
  ref.dispersion = 8192;
  memcpy(ref.id, "GPS\0", 4);
  ref.utcUs = clock.reference();
  return true;
}

inline bool reply(const uint8_t* q, size_t n, uint8_t* out, const Clock& clock,
                  int64_t rx, int64_t tx, bool confirmed) {
  if (!validRequest(q, n) || tx < rx) return false;
  int64_t t2, t3;
  Reference ref;
  if (confirmed && clock.at(rx, t2) && gnssAt(clock, tx, t3, ref))
    return buildReply(q, out, ref, t2, t3);
  return buildReply(q, out, ref, 0, 0);
}
}  // namespace pj02
