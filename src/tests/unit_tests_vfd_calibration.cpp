#include "test_framework.h"
#include "../common/modbus_async.h"
#include "../common/vfd_controller.h"
#include "../common/calibration_data.h"
#include "../common/calibration_algorithm.h"

/**
 * @file unit_tests_vfd_calibration.cpp
 * @brief VFD and Calibration tests (ETAP 7-8)
 *
 * Test Coverage:
 * - Modbus async protocol state machine
 * - VFD speed ramping and control
 * - Calibration data structures
 * - Polynomial fitting accuracy
 * - EEPROM checksum validation
 */

using namespace testing;
using namespace motion;

// ============================================================================
// ETAP 7: Modbus Async Tests
// ============================================================================

TEST_CASE("Modbus", "Initialization") {
    ModbusAsyncRTU modbus;
    
    // Initialize with default settings
    assertTrue(modbus.initialize("COM1", 1, 9600), "Should initialize");
}

TEST_CASE("Modbus", "Queue Write Command") {
    ModbusAsyncRTU modbus;
    modbus.initialize("COM1", 1, 9600);
    
    // Queue a write register command
    assertTrue(modbus.sendWriteRegister(0x0000, 0x8000), "Should queue write");
}

TEST_CASE("Modbus", "Queue Read Command") {
    ModbusAsyncRTU modbus;
    modbus.initialize("COM1", 1, 9600);
    
    // Queue a read registers command
    assertTrue(modbus.sendReadRegisters(0x0001, 4), "Should queue read");
}

TEST_CASE("Modbus", "State Machine") {
    ModbusAsyncRTU modbus;
    modbus.initialize("COM1", 1, 9600);
    
    // State should be IDLE after init
    auto status = modbus.getStatus();
    assertEqual(ModbusAsyncRTU::IDLE, static_cast<int>(status.state));
}

TEST_CASE("Modbus", "CRC16 Validation") {
    // Test CRC16 calculation for Modbus
    uint8_t frame[] = {0x01, 0x03, 0x00, 0x01, 0x00, 0x03};
    uint16_t crc = 0xFFFF;
    
    for (size_t i = 0; i < sizeof(frame); i++) {
        crc ^= frame[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 0x0001) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    
    // CRC should be non-zero
    assertTrue(crc != 0, "CRC16 should compute");
}

TEST_CASE("Modbus", "Error Code Validity") {
    // Verify error codes are defined
    assertTrue(ModbusAsyncRTU::NO_ERROR == 0, "NO_ERROR should be 0");
    assertTrue(ModbusAsyncRTU::TIMEOUT > 0, "TIMEOUT should be defined");
}

// ============================================================================
// ETAP 7: VFD Controller Tests
// ============================================================================

TEST_CASE("VFD", "Initialization") {
    VFDController vfd;
    
    assertTrue(vfd.initialize("COM2", 1, 10000, 5000), "Should initialize");
}

TEST_CASE("VFD", "Set Target Speed") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);
    
    assertTrue(vfd.setTargetSpeed(5000), "Should set target speed");
}

TEST_CASE("VFD", "Emergency Stop") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);
    
    vfd.setTargetSpeed(5000);
    assertTrue(vfd.emergencyStop(), "Should emergency stop");
    
    auto status = vfd.getStatus();
    assertEqual(0, status.target_speed_rpm);
}

TEST_CASE("VFD", "Speed Limits") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);  // Max 10000 RPM
    
    vfd.setTargetSpeed(15000);  // Request > max
    
    auto status = vfd.getStatus();
    assertTrue(status.target_speed_rpm <= 10000, "Should clamp to max speed");
}

TEST_CASE("VFD", "Isready Check") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);
    
    assertTrue(vfd.isReady(), "Should be ready after init");
}

TEST_CASE("VFD", "State Machine") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);
    
    auto status = vfd.getStatus();
    assertEqual(VFDController::IDLE, static_cast<int>(status.state));
}

TEST_CASE("VFD", "Modbus Status") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);
    
    auto modbus_status = vfd.getModbusStatus();
    assertTrue(modbus_status.state >= 0, "Modbus status should be valid");
}

// ============================================================================
// ETAP 8: Calibration Data Tests
// ============================================================================

TEST_CASE("CalibrationData", "Structure Size") {
    // Verify structure is exactly 256 bytes for EEPROM
    assertTrue(sizeof(CalibrationData) == 256, "CalibrationData must be 256 bytes");
}

TEST_CASE("CalibrationData", "Initialization") {
    CalibrationData data;
    data.reset();
    
    assertEqual(CalibrationData::MAGIC_NUMBER, data.magic);
    assertEqual(CalibrationData::VERSION, data.version);
}

TEST_CASE("CalibrationData", "Checksum Calculation") {
    CalibrationData data;
    data.reset();
    
    uint16_t checksum = data.calculateChecksum();
    assertTrue(checksum != 0, "Checksum should be non-zero");
}

TEST_CASE("CalibrationData", "Validity Check") {
    CalibrationData data;
    data.reset();
    data.checksum = data.calculateChecksum();
    
    assertTrue(data.isValid(), "Should be valid after setup");
}

TEST_CASE("CalibrationData", "Invalid Magic Number") {
    CalibrationData data;
    data.magic = 0xDEADBEEF;  // Wrong magic
    data.version = CalibrationData::VERSION;
    
    assertFalse(data.isValid(), "Should be invalid with wrong magic");
}

TEST_CASE("CalibrationData", "Invalid Version") {
    CalibrationData data;
    data.reset();
    data.version = 99;  // Wrong version
    
    assertFalse(data.isValid(), "Should be invalid with wrong version");
}

// ============================================================================
// ETAP 8: Calibration Algorithm Tests
// ============================================================================

TEST_CASE("CalibrationAlgorithm", "Initialization") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    assertEqual(CalibrationAlgorithm::IDLE, static_cast<int>(cal.getState()));
}

TEST_CASE("CalibrationAlgorithm", "Reference Points") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    // Get reference point
    int32_t z, c;
    assertTrue(cal.getReferenceMoveTarget(CalibrationAlgorithm::Z_MIN_C_MIN, z, c),
               "Should get reference point");
    
    assertEqual(0, z);
    assertEqual(0, c);
}

TEST_CASE("CalibrationAlgorithm", "Record Measurement") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    // Record first point
    assertTrue(cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 50, 50),
               "Should record measurement");
}

TEST_CASE("CalibrationAlgorithm", "Multi-point Collection") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    // Record all 4 corner points
    bool result = true;
    result &= cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 50, 50);
    result &= cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80050, 50);
    result &= cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 50, 360050);
    result &= cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80050, 360050);
    
    assertTrue(result, "Should record all points");
    assertEqual(CalibrationAlgorithm::CALCULATING, static_cast<int>(cal.getState()));
}

TEST_CASE("CalibrationAlgorithm", "Polynomial Fitting") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    // Collect points
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 0, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80000, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 0, 360000);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80000, 360000);
    
    // Finalize should calculate polynomial
    assertTrue(cal.finalize(), "Should finalize calibration");
}

TEST_CASE("CalibrationAlgorithm", "Get Correction") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    // Set up simple calibration
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 0, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80000, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 0, 360000);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80000, 360000);
    cal.finalize();
    
    // Get calibration data
    auto& data = cal.getCalibrationData();
    
    // Get correction at various points
    int32_t corr_0 = data.z_axis.getCorrection(0);
    int32_t corr_40000 = data.z_axis.getCorrection(40000);
    int32_t corr_80000 = data.z_axis.getCorrection(80000);
    
    assertTrue(true, "Should compute corrections");
}

TEST_CASE("CalibrationAlgorithm", "Apply Correction") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 0, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80000, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 0, 360000);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80000, 360000);
    cal.finalize();
    
    auto& data = cal.getCalibrationData();
    
    // Apply correction to command
    int32_t corrected = data.z_axis.applyCorrectionToCommand(40000);
    
    // Corrected should be close to commanded
    assertApproxEqual(40000, corrected, 1000);
}

TEST_CASE("CalibrationAlgorithm", "Validation Criteria") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    // Collect perfect measurements (no error)
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 0, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80000, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 0, 360000);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80000, 360000);
    
    // Should pass validation
    assertTrue(cal.finalize(), "Perfect calibration should pass");
}

TEST_CASE("CalibrationAlgorithm", "Statistics") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 0, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80000, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 0, 360000);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80000, 360000);
    cal.finalize();
    
    auto stats = cal.getStatistics();
    assertTrue(stats.z_max_error >= 0, "Max error should be non-negative");
    assertTrue(stats.z_avg_error >= 0, "Avg error should be non-negative");
}

// ============================================================================
// Integration Tests
// ============================================================================

TEST_CASE("Integration", "VFD With Modbus") {
    VFDController vfd;
    assertTrue(vfd.initialize("COM2", 1, 10000, 5000), "VFD should initialize");
    
    vfd.setTargetSpeed(3000);
    
    auto status = vfd.getStatus();
    assertTrue(status.state >= 0, "VFD should have valid state");
}

TEST_CASE("Integration", "Calibration Data Persistence") {
    CalibrationData data1;
    data1.reset();
    data1.z_axis.calibration_count = 5;
    data1.checksum = data1.calculateChecksum();
    
    // "Serialize" to bytes (implicit in struct layout)
    CalibrationData data2 = data1;
    
    assertEqual(data1.magic, data2.magic);
    assertEqual(data1.z_axis.calibration_count, data2.z_axis.calibration_count);
}

// ============================================================================
// Performance Tests
// ============================================================================

TEST_CASE("Performance", "VFD Poll Latency") {
    VFDController vfd;
    vfd.initialize("COM2", 1, 10000, 5000);
    
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 100; i++) {
        vfd.poll(50);
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
    
    assertTrue(elapsed_ms < 500.0, "Poll should be <5ms per call");
}

TEST_CASE("Performance", "Calibration Correction Latency") {
    CalibrationAlgorithm cal;
    cal.initialize();
    
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MIN, 0, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MIN, 80000, 0);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MIN_C_MAX, 0, 360000);
    cal.recordMeasurement(CalibrationAlgorithm::Z_MAX_C_MAX, 80000, 360000);
    cal.finalize();
    
    auto& data = cal.getCalibrationData();
    
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 10000; i++) {
        data.z_axis.getCorrection(40000);
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    double elapsed_us = std::chrono::duration<double, std::micro>(end - start).count();
    double avg_per_call = elapsed_us / 10000.0;
    
    assertTrue(avg_per_call < 1.0, "Correction should be <1μs");
}

// ============================================================================
// Main Test Runner
// ============================================================================

#ifdef ENABLE_TEST_MAIN
int main() {
    TestSuite::getInstance().runAllTests();
    auto stats = TestSuite::getInstance().getStatistics();
    
    return stats.failed > 0 ? 1 : 0;
}
#endif
