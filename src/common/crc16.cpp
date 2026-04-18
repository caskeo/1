// ─────────────────────────────────────────────────────────────────────
// crc16.cpp — CRC16-CCITT implementation for protocol validation
// ─────────────────────────────────────────────────────────────────────
// ЭТАП 1: CRC16-CCITT (polynomial 0x1021, initial 0xFFFF)
// Used for packet integrity check in binary protocol
// ─────────────────────────────────────────────────────────────────────

#include "protocol.h"

namespace protocol {

// ─── CRC16-CCITT Lookup Table ───────────────────────────────────────
// Pre-computed table for fast CRC calculation
// Polynomial: 0x1021 (standard CCITT-TRUE / XMODEM)
// Init: 0xFFFF, Final XOR: 0x0000, Reflect Input: YES, Reflect Output: YES

static constexpr uint16_t CRC16_CCITT_TABLE[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50a5, 0x60c6, 0x70e7,
    0x8108, 0x9129, 0xa14a, 0xb16b, 0xc18c, 0xd1ad, 0xe1ce, 0xf1ef,
    0x1231, 0x0210, 0x3273, 0x2252, 0x52b5, 0x4294, 0x72f7, 0x62d6,
    0x9339, 0x8318, 0xb37b, 0xa35a, 0xd3bd, 0xc39c, 0xf3ff, 0xe3de,
    0x2462, 0x3443, 0x0420, 0x1401, 0x64e6, 0x74c7, 0x44a4, 0x5485,
    0xa56a, 0xb54b, 0x8528, 0x9509, 0xe5ee, 0xf5cf, 0xc5ac, 0xd58d,
    0x3653, 0x2672, 0x1611, 0x0630, 0x76d7, 0x66f6, 0x5695, 0x46b4,
    0xb75b, 0xa77a, 0x9719, 0x8738, 0xf7df, 0xe7fe, 0xd79d, 0xc7bc,
    0x48c4, 0x58e5, 0x6886, 0x78a7, 0x0840, 0x1861, 0x2802, 0x3823,
    0xc9cc, 0xd9ed, 0xe98e, 0xf9af, 0x8948, 0x9969, 0xa90a, 0xb92b,
    0x5af5, 0x4ad4, 0x7ab7, 0x6a96, 0x1a71, 0x0a50, 0x3a33, 0x2a12,
    0xdbfd, 0xcbdc, 0xfbbf, 0xeb9e, 0x9b79, 0x8b58, 0xbb3b, 0xab1a,
    0x6ca6, 0x7c87, 0x4ce4, 0x5cc5, 0x2c22, 0x3c03, 0x0c60, 0x1c41,
    0xedae, 0xfd8f, 0xcdec, 0xddcd, 0xad2a, 0xbd0b, 0x8d68, 0x9d49,
    0x7e97, 0x6eb6, 0x5ed5, 0x4ef4, 0x3e13, 0x2e32, 0x1e51, 0x0e70,
    0xff9f, 0xefbe, 0xdfdd, 0xcffc, 0xbf1b, 0xaf3a, 0x9f59, 0x8f78,
    0x9188, 0x81a9, 0xb1ca, 0xa1eb, 0xd10c, 0xc12d, 0xf14e, 0xe16f,
    0x1080, 0x00a1, 0x30c2, 0x20e3, 0x5004, 0x4025, 0x7046, 0x6067,
    0x83b9, 0x9398, 0xa3fb, 0xb3da, 0xc33d, 0xd31c, 0xe37f, 0xf35e,
    0x02b1, 0x1290, 0x22f3, 0x32d2, 0x4235, 0x5214, 0x6277, 0x7256,
    0xb5ea, 0xa5cb, 0x95a8, 0x8589, 0xf56e, 0xe54f, 0xd52c, 0xc50d,
    0x34e2, 0x24c3, 0x14a0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405,
    0xa7db, 0xb7fa, 0x8799, 0x97b8, 0xe75f, 0xf77e, 0xc71d, 0xd73c,
    0x26d3, 0x36f2, 0x0691, 0x16b0, 0x6657, 0x7676, 0x4615, 0x5634,
    0xd94c, 0xc96d, 0xf90e, 0xe92f, 0x99c8, 0x89e9, 0xb98a, 0xa9ab,
    0x5844, 0x4865, 0x7806, 0x6827, 0x18c0, 0x08e1, 0x3882, 0x28a3,
    0xcb7d, 0xdb5c, 0xeb3f, 0xfb1e, 0x8bf9, 0x9bd8, 0xabbb, 0xbb9a,
    0x4a75, 0x5a54, 0x6a37, 0x7a16, 0x0af1, 0x1ad0, 0x2ab3, 0x3a92,
    0xfd2e, 0xed0f, 0xdd6c, 0xcd4d, 0xbdaa, 0xad8b, 0x9de8, 0x8dc9,
    0x7c26, 0x6c07, 0x5c64, 0x4c45, 0x3ca2, 0x2c83, 0x1ce0, 0x0cc1,
    0xef1f, 0xff3e, 0xcf5d, 0xdf7c, 0xaf9b, 0xbfba, 0x8fd9, 0x9ff8,
    0x6e17, 0x7e36, 0x4e55, 0x5e74, 0x2e93, 0x3eb2, 0x0ed1, 0x1ef0
};

// ─── CRC16-CCITT Calculation ────────────────────────────────────────
// Algorithm: table-driven, with reflect input/output
// https://en.wikipedia.org/wiki/Cyclic_redundancy_check

uint16_t crc16_ccitt(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;  // Initial value
    
    for (size_t i = 0; i < len; i++) {
        uint8_t byte = data[i];
        
        // XOR with MSB of CRC, then shift left
        uint8_t tbl_idx = (byte ^ (crc >> 8)) & 0xFF;
        crc = ((crc << 8) ^ CRC16_CCITT_TABLE[tbl_idx]) & 0xFFFF;
    }
    
    // Final value (no final XOR for XMODEM/CCITT-TRUE)
    return crc;
}

// ─── Packet Validation ──────────────────────────────────────────────

bool verify_motion_segment(const MotionSegment& seg) {
    if (!seg.isValid()) {
        return false;  // Invalid markers
    }
    
    // Calculate expected CRC (over bytes 0-19)
    uint16_t expectedCrc = crc16_ccitt(reinterpret_cast<const uint8_t*>(&seg), 20);
    
    // Compare with stored CRC
    return (seg.crc16 == expectedCrc);
}

bool verify_machine_status(const MachineStatus& status) {
    if (!status.isValid()) {
        return false;  // Invalid markers
    }
    
    // Calculate expected CRC (over bytes 0-11)
    // startMarker (1) + lastSegmentId (1) + xPosFeedback (4) + cPosFeedback (4) + xVelocity (2) = 12 bytes
    uint16_t expectedCrc = crc16_ccitt(reinterpret_cast<const uint8_t*>(&status), 12);
    
    // Compare with stored CRC
    return (status.crc16 == expectedCrc);
}

// ─── CRC Assignment ────────────────────────────────────────────────

void set_crc_motion_segment(MotionSegment& seg) {
    // Zero out the CRC field before calculation
    seg.crc16 = 0;
    
    // Calculate CRC over all bytes except CRC field and end marker
    seg.crc16 = crc16_ccitt(reinterpret_cast<const uint8_t*>(&seg), 20);
}

void set_crc_machine_status(MachineStatus& status) {
    // Zero out the CRC field before calculation
    status.crc16 = 0;
    
    // Calculate CRC over core payload (12 bytes)
    status.crc16 = crc16_ccitt(reinterpret_cast<const uint8_t*>(&status), 12);
}

}  // namespace protocol

// ─── Unit Tests ────────────────────────────────────────────────────
// Test vectors for CRC16-CCITT validation

#ifdef CRC16_ENABLE_TESTS

#include <cassert>
#include <cstdio>

void test_crc16_ccitt() {
    // Test vector 1: Simple "123456789" (standard XMODEM test)
    const uint8_t testData1[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    uint16_t crc1 = protocol::crc16_ccitt(testData1, 9);
    printf("[TEST] CRC('123456789') = 0x%04X (expected 0x31C3)\n", crc1);
    assert(crc1 == 0x31C3);
    
    // Test vector 2: MotionSegment with all zeros
    protocol::MotionSegment seg{};
    seg.startMarker = 0xAA;
    seg.endMarker = 0xCC;
    seg.segmentId = 0;
    protocol::set_crc_motion_segment(seg);
    printf("[TEST] MotionSegment CRC = 0x%04X\n", seg.crc16);
    assert(protocol::verify_motion_segment(seg));
    
    // Test vector 3: MachineStatus with sample data
    protocol::MachineStatus status{};
    status.startMarker = 0xBB;
    status.endMarker = 0xCC;
    status.lastSegmentId = 42;
    status.xPosFeedback_mm_e3 = 1000;
    status.cPosFeedback_deg_e3 = 2000;
    protocol::set_crc_machine_status(status);
    printf("[TEST] MachineStatus CRC = 0x%04X\n", status.crc16);
    assert(protocol::verify_machine_status(status));
    
    printf("[TEST] All CRC16-CCITT tests passed!\n");
}

#endif  // CRC16_ENABLE_TESTS
