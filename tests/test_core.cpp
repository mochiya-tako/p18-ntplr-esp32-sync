#include "../firmware/gnss_ntp/p18.h"
#include <cassert>
#include <cstdio>
#include <string>

using pj02::second;
std::string nmea(std::string body) {
  unsigned sum = 0;
  for (char c : body) sum ^= static_cast<unsigned char>(c);
  char tail[4];
  snprintf(tail, sizeof tail, "*%02X", sum);
  return "$" + body + tail;
}
bool parse(const char* time, char status, const char* date, int64_t& t) {
  return pj02::rmc(nmea(std::string("GNRMC,") + time + "," + status +
                       ",,,,,,," + date + ",,,A").c_str(), t);
}
void testP18() {
  constexpr int64_t utc = 2085978496LL * second; // NTP era rollover.
  assert(pj02::p18SendUtc(utc + 100000, 0) == utc + second);
  assert(pj02::p18SendUtc(utc + 100000, 20000) == utc + 980000);
  assert(pj02::p18SendUtc(utc + 979000, 20000) == utc + 1980000);

  using D = pj02::P18Decision;
  assert(pj02::p18Decision(true, utc, 979000, utc + 979000, utc + 980000) == D::Wait);
  assert(pj02::p18Decision(true, utc, 980000, utc + 980000, utc + 980000) == D::Send);
  assert(pj02::p18Decision(false, utc, 980000, 0, utc + 980000) == D::Cancel);
  assert(pj02::p18Decision(true, utc, 980000, utc + 1001000, utc + 980000) == D::Cancel);
  assert(pj02::p18Decision(true, utc, 995000, utc + 995000, utc + 980000) == D::Cancel);

  uint8_t request[48] = {0x1b};
  assert(!pj02::validRequest(request, 48));
  assert(pj02::validRequest(request, 48, true));
  const uint8_t ip[4] = {192,0,2,12};
  uint8_t nonce[8] = {0,1,2,3,4,5,6,7};
  uint8_t upstream[48] = {0x24, 2};
  memcpy(upstream+24, nonce, 8);
  pj02::stamp(upstream+32, utc - 1000);
  pj02::stamp(upstream+40, utc + 1000);
  pj02::UpstreamClock clock;
  pj02::Reference ref;
  int64_t estimate;
  assert(!clock.at(12000, estimate, ref));
  assert(!clock.update(upstream, 47, nonce, ip, 0, 12000));
  upstream[24] ^= 1;
  assert(!clock.update(upstream, 48, nonce, ip, 0, 12000));
  upstream[24] ^= 1;
  assert(!clock.update(upstream, 48, nonce, ip, 0, 250001));
  assert(clock.update(upstream, 48, nonce, ip, 0, 12000));
  assert(clock.at(12000, estimate, ref) && estimate == utc + 6000);
  assert(ref.stratum == 3 && ref.leap == 0 && memcmp(ref.id, ip, 4) == 0);
  assert(!clock.at(12000 + 181 * second, estimate, ref));
  uint8_t reply[48];
  assert(pj02::buildReply(request, reply, ref, estimate, estimate + 974000));
  assert(reply[0] == 0x1c && reply[1] == 3);
  assert(pj02::upstreamTimestamp(reply+32) == utc + 6000);
  assert(pj02::upstreamTimestamp(reply+40) == utc + 980000);
  clock.reset();
  assert(!clock.at(12000, estimate, ref));
}

int main() {
  testP18();
  int64_t t, next, us;
  assert(parse("235959.00", 'A', "261126", t) && t == 1795737599);
  assert(parse("000000.000", 'A', "271126", next) && next == t + 1);
  assert(!parse("120000", 'V', "261126", next));
  assert(!parse("120000", 'A', "290225", next));
  assert(parse("120000", 'A', "290224", next));
  assert(!parse("235960", 'A', "261126", next));
  assert(!parse("120000.50", 'A', "261126", next));
  assert(!pj02::rmc("$GNRMC,235959.00,A,,,,,,,261126,,,A*00", next));

  pj02::Clock c;
  uint8_t q[48] = {0x23}, a[48];
  q[47] = 0x45;
  assert(pj02::reply(q, 48, a, c, 100, 101, true) && a[0] == 0xe4 && a[1] == 16);
  assert(!pj02::reply(q, 47, a, c, 0, 1, true));
  for (int i = 1; i <= 3; ++i) {
    c.edge(i, i*second);
    assert(c.sample(t+i, i*second + 200000, -1, 100000, 300000));
    assert(c.at(i*second + 200000, us) == (i == 3));
  }
  assert(us == (t+2)*second+200000);
  assert(pj02::reply(q, 48, a, c, 3250000, 3500000, true));
  assert(a[0] == 0x24 && a[1] == 1 && memcmp(a+24, q+40, 8) == 0);
  assert(a[36] == 0x40 && a[44] == 0x80);
  assert(pj02::reply(q, 48, a, c, 3250000, 3500000, false) && a[1] == 16);
  assert(!c.at(4500001, us));
  c.edge(4, 4*second);
  assert(c.sample(t+500, 4200000, -1, 100000, 300000));
  assert(!c.at(4200000, us));
  for (int i = 5; i <= 6; ++i) {
    c.edge(i, i*second);
    assert(c.sample(t+500+i-4, i*second+200000, -1, 100000, 300000));
  }
  assert(c.at(6200000, us));
  c.edge(8, 8*second);
  assert(!c.at(8000000, us));
  assert(!c.sample(t+504, 8400000, -1, 100000, 300000));
  q[0] = 0x24;
  assert(!pj02::reply(q, 48, a, c, 0, 1, true));
  pj02::stamp(a, 2085978496LL*second+500000);
  const uint8_t era[] = {0,0,0,0,0x80,0,0,0};
  assert(memcmp(a, era, sizeof era) == 0);
}
