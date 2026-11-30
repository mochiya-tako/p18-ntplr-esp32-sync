#pragma once
// Copy to p18_config.local.h to enable. All addresses are IPv4 octets.
constexpr bool p18Enabled = false;
constexpr uint8_t p18ClientIp[4] = {0, 0, 0, 0};
constexpr bool p18UseUpstream = true; // false: use validated GNSS only
constexpr uint8_t p18UpstreamIp[4] = {0, 0, 0, 0};
constexpr bool p18Align = false; // false gives the immediate control measurement
constexpr int64_t p18LeadUs = 0; // start with 0, then measure before compensating
constexpr bool p18AllowZeroTransmit = false; // enable only if a capture shows it
