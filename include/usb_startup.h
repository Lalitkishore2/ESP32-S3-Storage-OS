#pragma once
#include <stdint.h>
#include <string.h>

namespace UsbStartup {
constexpr unsigned limit = 7;
constexpr uint32_t budget = 30000;
constexpr uint32_t cablet = 0x152d0578;
constexpr uint32_t seagate = 0x0bc2ab24;
inline bool protectedId(uint32_t id) {
    return id == cablet || id == seagate;
}

// usb-host-msc 1.1.4 sends a 31-byte USB BOT command wrapper from a
// shorter packed struct. Copy only the command's defined bytes, then pad.
inline bool prepareCommand(uint8_t (&out)[31], const uint8_t* src) {
    if (memcmp(src, "USBC", 4)) return false;
    uint8_t length;
    switch (src[15]) {
        case 0x00: case 0x03: case 0x12: case 0x1e: length=6; break;
        case 0x25: case 0x28: case 0x2a: case 0x5a: length=10; break;
        default: return false;
    }
    if (src[14] < length) return false;
    memset(out, 0, sizeof(out));
    memcpy(out, src, 15+length);
    out[14]=length;
    return true;
}

constexpr uint32_t noSense = 0xffffffffu;

// WRITE(10) carries a big-endian LBA and sector count inside the little-endian
// BOT wrapper. Reject the entire request if either end crosses the allowed area.
inline bool writeWithin(const uint8_t (&packet)[31], uint32_t first, uint32_t sectors) {
    const uint32_t lba = (uint32_t(packet[17]) << 24) | (uint32_t(packet[18]) << 16) |
                         (uint32_t(packet[19]) << 8) | packet[20];
    const uint32_t n = (unsigned(packet[22]) << 8) | packet[23];
    uint32_t bytes;
    memcpy(&bytes, packet + 8, sizeof(bytes));
    return packet[15] == 0x2a && packet[12] == 0 && n && bytes == n * 512 &&
           lba >= first && n <= sectors && lba - first <= sectors - n &&
           lba <= UINT32_MAX - (n - 1);
}

// Do not keep polling absent media, a drive requesting intervention,
// or an explicit hardware, medium or illegal-command error.
inline bool retry(unsigned attempt, uint32_t elapsed, uint32_t sense, bool transport) {
    if (attempt >= limit || elapsed >= budget) return false;
    if (sense == noSense) return transport;
    unsigned key = sense >> 16;
    if (key == 2) return (sense & 0xff00) != 0x3a00 &&
                         (sense & 0xffff) != 0x0403 && (sense & 0xffff) != 0x0402;
    return key == 0 || key == 6 || key == 11;
}
inline uint32_t backoff(unsigned attempt) {
    return attempt == 1 ? 1000 : attempt == 2 ? 2000 : 3000;
}
}
