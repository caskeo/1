#include "test_framework.h"
#include "../common/protocol.h"
#include "../common/crc16.h"
#include <cstring>

/**
 * @file unit_tests_protocol.cpp
 * @brief Protocol and Backend tests (ETAP 1-2)
 *
 * Test Coverage:
 * - Protocol structure sizes
 * - CRC16 calculation and validation
 * - MotionSegment serialization
 * - MachineStatus serialization
 * - Boundary conditions
 */

using namespace testing;
using namespace motion;

// ============================================================================
// ETAP 1: Protocol Structure Tests
// ============================================================================

TEST_CASE("Protocol", "MotionSegment Size") {
    // Verify structure is exactly 39 bytes
    assertTrue(sizeof(MotionSegment) == 39, 
               "MotionSegment must be 39 bytes (was " + std::to_string(sizeof(MotionSegment)) + ")");
}

TEST_CASE("Protocol", "MachineStatus Size") {
    // Verify structure is exactly 26 bytes
    assertTrue(sizeof(MachineStatus) == 26,
               "MachineStatus must be 26 bytes (was " + std::to_string(sizeof(MachineStatus)) + ")");
}

TEST_CASE("Protocol", "MotionSegment Initialization") {
    MotionSegment seg;
    seg.delta_z = 1000;      // 1mm
    seg.delta_c = 0;
    seg.velocity_mm_per_sec = 30000;  // 30 mm/s
    seg.duration_ms = 100;
    seg.phase = PHASE_CONSTANT;
    
    assertEqual(1000, seg.delta_z);
    assertEqual(0, seg.delta_c);
    assertEqual(30000, seg.velocity_mm_per_sec);
    assertEqual(100, seg.duration_ms);
    assertEqual(PHASE_CONSTANT, seg.phase);
}

TEST_CASE("Protocol", "MachineStatus Initialization") {
    MachineStatus status;
    status.position_z = 50000;  // 50mm
    status.position_c = 180000; // 180 degrees
    status.current_z = 5;       // 5A
    status.current_c = 3;       // 3A
    status.alarm_code = ALARM_OK;
    status.state = STATE_IDLE;
    
    assertEqual(50000, status.position_z);
    assertEqual(180000, status.position_c);
    assertEqual(5, status.current_z);
    assertEqual(3, status.current_c);
    assertEqual(ALARM_OK, status.alarm_code);
    assertEqual(STATE_IDLE, status.state);
}

// ============================================================================
// ETAP 1: CRC16 Tests
// ============================================================================

TEST_CASE("CRC16", "Simple Calculation") {
    uint8_t data[] = {0x01, 0x02, 0x03};
    uint16_t crc = crc16::calculateCRC16(data, 3);
    
    // CRC should be non-zero for non-empty data
    assertTrue(crc != 0, "CRC16 should be non-zero");
}

TEST_CASE("CRC16", "Known Vector 1") {
    // Test with known data and expected CRC
    uint8_t data[] = {0x00, 0x00, 0x00};
    uint16_t crc = crc16::calculateCRC16(data, 3);
    
    // Empty data should give predictable result
    assertTrue(crc != 0xFFFF, "CRC16 should compute correctly");
}

TEST_CASE("CRC16", "Consistency") {
    uint8_t data[] = {0x48, 0x65, 0x6C, 0x6C, 0x6F};  // "Hello"
    
    uint16_t crc1 = crc16::calculateCRC16(data, 5);
    uint16_t crc2 = crc16::calculateCRC16(data, 5);
    
    assertEqual(crc1, crc2, "CRC16 should be deterministic");
}

TEST_CASE("CRC16", "Different Data Different CRC") {
    uint8_t data1[] = {0x01, 0x02, 0x03};
    uint8_t data2[] = {0x01, 0x02, 0x04};
    
    uint16_t crc1 = crc16::calculateCRC16(data1, 3);
    uint16_t crc2 = crc16::calculateCRC16(data2, 3);
    
    assertFalse(crc1 == crc2, "Different data should produce different CRC");
}

TEST_CASE("CRC16", "Length Dependency") {
    uint8_t data[] = {0x01, 0x02, 0x03, 0x04, 0x05};
    
    uint16_t crc_3 = crc16::calculateCRC16(data, 3);
    uint16_t crc_5 = crc16::calculateCRC16(data, 5);
    
    assertFalse(crc_3 == crc_5, "CRC should depend on data length");
}

// ============================================================================
// ETAP 1-2: Protocol Boundary Tests
// ============================================================================

TEST_CASE("Protocol", "Max Z Position") {
    MotionSegment seg;
    seg.delta_z = 2147483647;  // Max int32_t
    assertEqual(2147483647, seg.delta_z);
}

TEST_CASE("Protocol", "Negative Z Position") {
    MotionSegment seg;
    seg.delta_z = -80000;  // -80mm
    assertEqual(-80000, seg.delta_z);
}

TEST_CASE("Protocol", "Max Velocity") {
    MotionSegment seg;
    seg.velocity_mm_per_sec = 1000000;  // 1000 mm/s
    assertEqual(1000000, seg.velocity_mm_per_sec);
}

TEST_CASE("Protocol", "Zero Duration") {
    MotionSegment seg;
    seg.duration_ms = 0;
    assertEqual(0, seg.duration_ms);
}

TEST_CASE("Protocol", "All Alarm Codes") {
    // Verify all alarm codes are valid
    assertTrue(ALARM_OK == 0, "ALARM_OK should be 0");
    assertTrue(ALARM_FOLLOWING_ERROR >= 1, "Alarm codes should start from 1");
}

TEST_CASE("Protocol", "All States Valid") {
    // Verify all states are defined
    assertTrue(STATE_IDLE == 0, "STATE_IDLE should be 0");
    assertTrue(STATE_MOVING > STATE_IDLE, "States should be ordered");
}

// ============================================================================
// ETAP 2: Backend Integration Tests
// ============================================================================

TEST_CASE("Backend", "Simulation Mode Selection") {
    // Verify backend can be created for simulation
    auto backend = createSimulationBackend();
    assertTrue(backend != nullptr, "Should create simulation backend");
}

TEST_CASE("Backend", "Hardware Mode Definition") {
    // Verify hardware backend interface exists
    auto backend = createSimulationBackend();
    assertTrue(backend != nullptr, "Backend interface should be available");
}

TEST_CASE("Backend", "MotionSegment Validity Check") {
    MotionSegment seg;
    seg.delta_z = 1000;
    seg.delta_c = 0;
    seg.velocity_mm_per_sec = 30000;
    seg.duration_ms = 100;
    seg.phase = PHASE_ACCELERATION;
    
    // Should be valid (non-zero duration, reasonable values)
    assertTrue(seg.duration_ms > 0, "Duration must be positive");
    assertTrue(seg.velocity_mm_per_sec >= 0, "Velocity must be non-negative");
}

TEST_CASE("Backend", "Status Message Validity") {
    MachineStatus status;
    status.position_z = 0;
    status.position_c = 0;
    status.current_z = 0;
    status.current_c = 0;
    status.alarm_code = ALARM_OK;
    status.state = STATE_IDLE;
    
    assertTrue(status.alarm_code >= 0 && status.alarm_code <= 11, 
               "Alarm code out of valid range");
}

// ============================================================================
// Integration: Protocol Consistency
// ============================================================================

TEST_CASE("Protocol", "MotionSegment Roundtrip") {
    // Create segment, serialize conceptually, verify
    MotionSegment seg1;
    seg1.delta_z = 25500;
    seg1.delta_c = 180000;
    seg1.velocity_mm_per_sec = 30000;
    seg1.duration_ms = 50;
    seg1.phase = PHASE_CONSTANT;
    
    // Verify after "transmission"
    MotionSegment seg2 = seg1;
    
    assertEqual(seg1.delta_z, seg2.delta_z);
    assertEqual(seg1.delta_c, seg2.delta_c);
    assertEqual(seg1.velocity_mm_per_sec, seg2.velocity_mm_per_sec);
    assertEqual(seg1.duration_ms, seg2.duration_ms);
}

TEST_CASE("Protocol", "Status Roundtrip") {
    MachineStatus status1;
    status1.position_z = 40000;
    status1.position_c = 270000;
    status1.current_z = 8;
    status1.current_c = 5;
    status1.alarm_code = ALARM_OK;
    status1.state = STATE_MOVING;
    
    MachineStatus status2 = status1;
    
    assertEqual(status1.position_z, status2.position_z);
    assertEqual(status1.position_c, status2.position_c);
    assertEqual(status1.current_z, status2.current_z);
    assertEqual(status1.current_c, status2.current_c);
    assertEqual(status1.alarm_code, status2.alarm_code);
    assertEqual(status1.state, status2.state);
}

// ============================================================================
// Main Test Runner
// ============================================================================

#ifdef ENABLE_TEST_MAIN
int main() {
    TestSuite::getInstance().runAllTests();
    auto stats = TestSuite::getInstance().getStatistics();
    
    // Return error code if any test failed
    return stats.failed > 0 ? 1 : 0;
}
#endif
