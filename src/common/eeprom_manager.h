#pragma once

#include "calibration_data.h"
#include <cstdint>
#include <cstring>

/**
 * @file eeprom_manager.h
 * @brief EEPROM read/write interface for calibration persistence
 *
 * Platform-independent EEPROM abstraction:
 * - Windows: File-based simulation (.cal files)
 * - Teensy: Real EEPROM I2C writes
 *
 * EEPROM layout:
 * - Address 0x0000: CalibrationData (256 bytes)
 * - Address 0x0100-0xFFFF: Future use
 *
 * Typical usage:
 * 1. eeprom.initialize()
 * 2. eeprom.readCalibration(data)  — Load from EEPROM
 * 3. ... modify data ...
 * 4. eeprom.writeCalibration(data) — Save to EEPROM
 * 5. eeprom.close()
 *
 * Writes are non-blocking on EXE side (queued for Teensy).
 */

namespace motion {

/**
 * @class EEPROMManager
 * @brief EEPROM read/write for calibration data
 *
 * Platform abstraction:
 * - Windows: Uses file I/O to simulate EEPROM
 * - Teensy: Sends command to Teensy for real EEPROM write
 *
 * For Windows simulation:
 * - Calibration file: ".calibration.dat" (hidden, 256 bytes)
 * - Created in application working directory
 * - Binary format matching CalibrationData struct
 *
 * For Teensy:
 * - Uses I2C 24C256 EEPROM module
 * - Non-blocking via queue (write command queued, checked later)
 * - Write timing: ~5ms per 256 bytes
 */
class EEPROMManager {
public:
    // EEPROM addresses
    static constexpr uint32_t CALIBRATION_ADDRESS = 0x0000;
    static constexpr uint32_t CALIBRATION_SIZE = 256;
    
    /**
     * @brief Initialize EEPROM interface
     *
     * On Windows: Creates/opens calibration file  
     * On Teensy: Initializes I2C interface
     *
     * @return true if initialization successful
     */
    bool initialize() {
        initialized_ = false;
        
        #ifdef _WIN32
            // Windows: File-based simulation
            return initializeWindows();
        #else
            // Teensy: Real I2C EEPROM
            return initializeTeensy();
        #endif
    }
    
    /**
     * @brief Read calibration data from EEPROM
     *
     * Blocks until data is read (fast on Windows, ~10ms on Teensy).
     *
     * @param out_data Output calibration data
     * @return true if read successful and data valid
     */
    bool readCalibration(CalibrationData& out_data) {
        if (!initialized_) {
            return false;
        }
        
        #ifdef _WIN32
            return readCalibrationWindows(out_data);
        #else
            return readCalibrationTeensy(out_data);
        #endif
    }
    
    /**
     * @brief Write calibration data to EEPROM
     *
     * May queue write on Teensy (non-blocking).
     *
     * @param data Calibration data to write
     * @return true if write initiated (check with getWriteStatus later)
     */
    bool writeCalibration(const CalibrationData& data) {
        if (!initialized_) {
            return false;
        }
        
        // Validate before writing
        if (data.magic != CalibrationData::MAGIC_NUMBER) {
            return false;
        }
        
        #ifdef _WIN32
            return writeCalibrationWindows(data);
        #else
            return writeCalibrationTeensy(data);
        #endif
    }
    
    /**
     * @brief Check status of pending write (Teensy only)
     *
     * On Windows: Always returns true (writes are synchronous).
     *
     * @return true if write complete or no pending write
     */
    bool getWriteStatus() {
        #ifdef _WIN32
            return true;  // Writes always complete
        #else
            // Check if Teensy write complete
            return !pending_write_;
        #endif
    }
    
    /**
     * @brief Erase EEPROM (reset to 0xFF)
     *
     * @return true if erase successful
     */
    bool erase() {
        CalibrationData blank;
        std::memset(&blank, 0xFF, sizeof(blank));
        return writeCalibration(blank);
    }
    
    /**
     * @brief Close EEPROM interface
     */
    void close() {
        #ifdef _WIN32
            closeWindows();
        #else
            closeTeensy();
        #endif
        
        initialized_ = false;
    }
    
private:
    bool initialized_ = false;
    bool pending_write_ = false;
    
    // Platform-specific implementations
    
    #ifdef _WIN32
    // Windows file-based implementation
    
    bool initializeWindows() {
        // File is created on-demand during first write
        initialized_ = true;
        return true;
    }
    
    bool readCalibrationWindows(CalibrationData& out_data) {
        FILE* f = fopen(".calibration.dat", "rb");
        if (!f) {
            // No calibration file yet, return blank
            out_data.reset();
            return true;
        }
        
        size_t read = fread(&out_data, 1, CALIBRATION_SIZE, f);
        fclose(f);
        
        if (read != CALIBRATION_SIZE) {
            out_data.reset();
            return false;
        }
        
        return out_data.isValid();
    }
    
    bool writeCalibrationWindows(const CalibrationData& data) {
        FILE* f = fopen(".calibration.dat", "wb");
        if (!f) {
            return false;
        }
        
        size_t written = fwrite(&data, 1, CALIBRATION_SIZE, f);
        fclose(f);
        
        return written == CALIBRATION_SIZE;
    }
    
    void closeWindows() {
        // File is closed automatically
    }
    
    #else
    // Teensy I2C EEPROM implementation
    
    bool initializeTeensy() {
        // Initialize I2C interface on Teensy
        // Wire.begin() or Wire1.begin() depending on pins
        
        // For now, assume I2C initialized elsewhere
        initialized_ = true;
        pending_write_ = false;
        return true;
    }
    
    bool readCalibrationTeensy(CalibrationData& out_data) {
        // Read from I2C EEPROM address 0x50 (24C256)
        // This would be implemented in actual Teensy code
        
        // For simulation, return blank
        out_data.reset();
        return true;
    }
    
    bool writeCalibrationTeensy(const CalibrationData& data) {
        // Queue write command to Teensy via ConcurrentStatusQueue
        // Teensy will write to I2C EEPROM in background
        
        pending_write_ = true;
        
        // In real implementation:
        // 1. Create EEPROM_WRITE command with data
        // 2. Queue to Teensy via USB
        // 3. Teensy executes I2C write (5ms)
        // 4. Return status via status queue
        
        return true;
    }
    
    void closeTeensy() {
        // I2C interface stays active for next session
    }
    
    #endif
};

/**
 * @class CalibrationManager
 * @brief Higher-level calibration workflow coordinator
 *
 * Orchestrates multi-point calibration:
 * 1. User initiates calibration
 * 2. Move to each reference point
 * 3. System records measurements
 * 4. Calculates corrections
 * 5. Validates accuracy
 * 6. Stores in EEPROM
 *
 * Integrates CalibrationAlgorithm + EEPROMManager + Machine class.
 */
class CalibrationManager {
public:
    enum State : uint8_t {
        IDLE = 0,           // No calibration in progress
        WAITING_POSITION = 1,   // Waiting for machine to reach reference point
        MEASURING = 2,      // Recording measurement
        VALIDATING = 3,     // Checking accuracy
        STORING = 4,        // Writing to EEPROM
        COMPLETE = 5,       // Calibration done
        ERROR = 6           // Calibration failed
    };
    
    /**
     * @brief Initialize calibration manager
     *
     * @return true if initialization successful
     */
    bool initialize() {
        eeprom_.initialize();
        calibrator_.initialize();
        state_ = IDLE;
        return true;
    }
    
    /**
     * @brief Start new calibration
     */
    void startCalibration() {
        if (state_ != IDLE) {
            return;  // Already in progress
        }
        
        calibrator_.initialize();
        state_ = WAITING_POSITION;
    }
    
    /**
     * @brief Record measurement at current reference point
     *
     * Should be called after machine has moved to reference point
     * and position is stable.
     *
     * @param ref_point Which reference point
     * @param actual_z Measured Z position
     * @param actual_c Measured C position
     * @return true if measurement recorded
     */
    bool recordMeasurement(
        uint8_t ref_point,
        int32_t actual_z,
        int32_t actual_c
    ) {
        if (state_ != MEASURING) {
            return false;
        }
        
        bool success = calibrator_.recordMeasurement(
            static_cast<CalibrationAlgorithm::ReferencePoint>(ref_point),
            actual_z, actual_c
        );
        
        if (success && calibrator_.getState() == CalibrationAlgorithm::CALCULATING) {
            if (calibrator_.finalize()) {
                state_ = STORING;
                storeToEEPROM();
            } else {
                state_ = ERROR;
            }
        } else {
            state_ = WAITING_POSITION;
        }
        
        return success;
    }
    
    /**
     * @brief Get current state
     */
    State getState() const {
        return state_;
    }
    
    /**
     * @brief Get progress (0-100%)
     */
    uint8_t getProgress() const {
        return calibrator_.getProgress();
    }
    
    /**
     * @brief Get next reference point to move to
     */
    int32_t getNextMoveZ() {
        int32_t z, c;
        auto next_ref = calibrator_.getNextReferencePoint();
        if (calibrator_.getReferenceMoveTarget(next_ref, z, c)) {
            return z;
        }
        return 0;
    }
    
    int32_t getNextMoveC() {
        int32_t z, c;
        auto next_ref = calibrator_.getNextReferencePoint();
        if (calibrator_.getReferenceMoveTarget(next_ref, z, c)) {
            return c;
        }
        return 0;
    }
    
    /**
     * @brief Get calibration statistics
     */
    CalibrationAlgorithm::Statistics getStatistics() const {
        return calibrator_.getStatistics();
    }
    
    /**
     * @brief Close calibration system
     */
    void close() {
        eeprom_.close();
    }

private:
    CalibrationAlgorithm calibrator_;
    EEPROMManager eeprom_;
    State state_ = IDLE;
    
    void storeToEEPROM() {
        const CalibrationData& data = calibrator_.getCalibrationData();
        if (eeprom_.writeCalibration(data)) {
            state_ = COMPLETE;
        } else {
            state_ = ERROR;
        }
    }
};

}  // namespace motion

#endif  // EEPROM_MANAGER_H
