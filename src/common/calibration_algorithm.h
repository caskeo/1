#pragma once

#include "calibration_data.h"
#include <cstdint>
#include <vector>
#include <algorithm>
#include <cmath>

/**
 * @file calibration_algorithm.h
 * @brief Multi-point calibration reference algorithm
 *
 * Implements calibration workflow:
 * 1. Move to reference point
 * 2. Measure actual position
 * 3. Record error
 * 4. Repeat at 4 reference points (corners + center)
 * 5. Calculate polynomial correction
 * 6. Store in EEPROM
 *
 * Reference points (for 80mm Z travel, 360° C rotation):
 * - Z_MIN (0mm) + C_MIN (0°) — Bottom-left
 * - Z_MAX (80mm) + C_MIN (0°) — Top-left
 * - Z_MIN (0mm) + C_MAX (360°) — Bottom-right
 * - Z_MAX (80mm) + C_MAX (360°) — Top-right
 * - CENTER (40mm, 180°) — Center point for validation
 *
 * Target accuracy: ±0.1mm (100 units in fixed-point)
 */

namespace motion {

/**
 * @class CalibrationAlgorithm
 * @brief Multi-point calibration reference system
 *
 * Typical usage:
 * 1. calibrator.initialize()
 * 2. Move to reference point 0
 * 3. calibrator.recordMeasurement(0, actual_z, actual_c)
 * 4. ... repeat for all 5 points
 * 5. calibrator.finalize()
 * 6. Get corrected calibration data
 *
 * All operations non-blocking (<1ms).
 */
class CalibrationAlgorithm {
public:
    // Calibration states
    enum State : uint8_t {
        IDLE = 0,           // Waiting for commands
        MEASURING_Z = 1,    // Measuring Z-axis reference point
        MEASURING_C = 2,    // Measuring C-axis reference point
        CALCULATING = 3,    // Computing polynomial coefficients
        COMPLETE = 4,       // Calibration finished
        ERROR = 5           // Error during calibration
    };
    
    // Reference point identifiers
    enum ReferencePoint : uint8_t {
        Z_MIN_C_MIN = 0,    // Bottom-left (0mm, 0°)
        Z_MAX_C_MIN = 1,    // Top-left (80mm, 0°)
        Z_MIN_C_MAX = 2,    // Bottom-right (0mm, 360°)
        Z_MAX_C_MAX = 3,    // Top-right (80mm, 360°)
        CENTER = 4,         // Center for validation (40mm, 180°)
        NUM_REFERENCE_POINTS = 5
    };
    
    /**
     * @brief Initialize calibration algorithm
     *
     * Resets state and prepares for new calibration.
     */
    void initialize() {
        state_ = IDLE;
        current_point_ = 0;
        calibration_data_.reset();
        error_state_ = 0;
    }
    
    /**
     * @brief Get next reference point to measure
     *
     * @return Reference point identifier
     */
    ReferencePoint getNextReferencePoint() const {
        if (current_point_ >= NUM_REFERENCE_POINTS) {
            return NUM_REFERENCE_POINTS;  // Invalid
        }
        return static_cast<ReferencePoint>(current_point_);
    }
    
    /**
     * @brief Get commanded position for reference point
     *
     * @param ref_point Reference point ID
     * @param out_z Commanded Z position (mm × 1000)
     * @param out_c Commanded C position (deg × 1000)
     * @return true if valid reference point
     */
    bool getReferenceMoveTarget(
        ReferencePoint ref_point,
        int32_t& out_z,
        int32_t& out_c
    ) const {
        // Reference workspace boundaries
        static constexpr int32_t Z_MIN = 0;        // 0mm
        static constexpr int32_t Z_MAX = 80000;    // 80mm (mm × 1000)
        static constexpr int32_t Z_CENTER = 40000; // 40mm
        
        static constexpr int32_t C_MIN = 0;        // 0°
        static constexpr int32_t C_MAX = 360000;   // 360° (deg × 1000)
        static constexpr int32_t C_CENTER = 180000; // 180°
        
        switch (ref_point) {
            case Z_MIN_C_MIN:
                out_z = Z_MIN;
                out_c = C_MIN;
                return true;
                
            case Z_MAX_C_MIN:
                out_z = Z_MAX;
                out_c = C_MIN;
                return true;
                
            case Z_MIN_C_MAX:
                out_z = Z_MIN;
                out_c = C_MAX;
                return true;
                
            case Z_MAX_C_MAX:
                out_z = Z_MAX;
                out_c = C_MAX;
                return true;
                
            case CENTER:
                out_z = Z_CENTER;
                out_c = C_CENTER;
                return true;
                
            default:
                return false;
        }
    }
    
    /**
     * @brief Record measurement at current reference point
     *
     * Should be called after moving to reference position
     * and measuring actual position with encoders.
     *
     * @param ref_point Reference point ID
     * @param actual_z Measured Z position (mm × 1000)
     * @param actual_c Measured C position (deg × 1000)
     * @param load_percent Current motor load (0-100)
     * @return true if measurement recorded successfully
     */
    bool recordMeasurement(
        ReferencePoint ref_point,
        int32_t actual_z,
        int32_t actual_c,
        uint16_t load_percent = 0
    ) {
        if (state_ == COMPLETE || state_ == ERROR) {
            return false;
        }
        
        if (ref_point >= NUM_REFERENCE_POINTS) {
            error_state_ = ERROR_INVALID_REFERENCE_POINT;
            state_ = ERROR;
            return false;
        }
        
        // Get commanded position for this reference point
        int32_t cmd_z, cmd_c;
        if (!getReferenceMoveTarget(ref_point, cmd_z, cmd_c)) {
            error_state_ = ERROR_INVALID_REFERENCE_POINT;
            state_ = ERROR;
            return false;
        }
        
        // Record Z-axis calibration
        auto& z_cal = calibration_data_.z_axis;
        if (ref_point < AxisCalibration::NUM_POINTS) {
            z_cal.points[ref_point].commanded = cmd_z;
            z_cal.points[ref_point].actual = actual_z;
            z_cal.points[ref_point].load_percent = load_percent;
        }
        
        // Record C-axis calibration (use same point index)
        auto& c_cal = calibration_data_.c_axis;
        if (ref_point < AxisCalibration::NUM_POINTS) {
            c_cal.points[ref_point].commanded = cmd_c;
            c_cal.points[ref_point].actual = actual_c;
            c_cal.points[ref_point].load_percent = load_percent;
        }
        
        // Move to next point
        current_point_++;
        
        if (current_point_ >= NUM_REFERENCE_POINTS) {
            state_ = CALCULATING;
        } else {
            state_ = MEASURING_Z;  // Ready for next Z measurement
        }
        
        return true;
    }
    
    /**
     * @brief Finalize calibration after all measurements
     *
     * Calculates polynomial coefficients and validates accuracy.
     *
     * @return true if calibration successful (within accuracy bounds)
     */
    bool finalize() {
        if (state_ != CALCULATING) {
            error_state_ = ERROR_INVALID_STATE;
            return false;
        }
        
        // Calculate polynomial corrections
        calibration_data_.finalize();
        
        // Validate accuracy
        if (!validateCalibration()) {
            error_state_ = ERROR_ACCURACY_FAIL;
            state_ = ERROR;
            return false;
        }
        
        state_ = COMPLETE;
        return true;
    }
    
    /**
     * @brief Validate calibration accuracy
     *
     * Checks that average error < 500 units (0.5mm)
     * and max error < 1000 units (1mm).
     *
     * @return true if within acceptable bounds
     */
    bool validateCalibration() const {
        // Check Z-axis accuracy
        if (calibration_data_.z_axis.max_error > 1000) {
            return false;  // Max error > 1mm
        }
        if (calibration_data_.z_axis.avg_error > 500) {
            return false;  // Average error > 0.5mm
        }
        
        // Check C-axis accuracy
        if (calibration_data_.c_axis.max_error > 1000) {
            return false;
        }
        if (calibration_data_.c_axis.avg_error > 500) {
            return false;
        }
        
        return true;
    }
    
    /**
     * @brief Get current calibration state
     */
    State getState() const {
        return state_;
    }
    
    /**
     * @brief Get current progress (0-100%)
     */
    uint8_t getProgress() const {
        if (state_ == IDLE) return 0;
        if (state_ == COMPLETE) return 100;
        if (state_ == ERROR) return 0;
        
        // (current_point / NUM_REFERENCE_POINTS) * 100
        return static_cast<uint8_t>(
            (current_point_ * 100) / NUM_REFERENCE_POINTS
        );
    }
    
    /**
     * @brief Get current error state (if any)
     */
    uint8_t getErrorState() const {
        return error_state_;
    }
    
    /**
     * @brief Get calibrated data
     */
    const CalibrationData& getCalibrationData() const {
        return calibration_data_;
    }
    
    CalibrationData& getCalibrationDataMutable() {
        return calibration_data_;
    }
    
    /**
     * @brief Get calibration statistics
     */
    struct Statistics {
        uint16_t z_max_error;
        uint16_t z_avg_error;
        uint16_t c_max_error;
        uint16_t c_avg_error;
        uint8_t z_valid;
        uint8_t c_valid;
    };
    
    Statistics getStatistics() const {
        return {
            .z_max_error = calibration_data_.z_axis.max_error,
            .z_avg_error = calibration_data_.z_axis.avg_error,
            .c_max_error = calibration_data_.c_axis.max_error,
            .c_avg_error = calibration_data_.c_axis.avg_error,
            .z_valid = calibration_data_.z_axis.valid_flag,
            .c_valid = calibration_data_.c_axis.valid_flag
        };
    }
    
    /**
     * @brief Error codes
     */
    enum ErrorCode : uint8_t {
        ERROR_NONE = 0,
        ERROR_INVALID_STATE = 1,
        ERROR_INVALID_REFERENCE_POINT = 2,
        ERROR_ACCURACY_FAIL = 3,
        ERROR_TIMEOUT = 4,
        ERROR_EEPROM_WRITE = 5
    };

private:
    State state_ = IDLE;
    uint8_t current_point_ = 0;
    uint8_t error_state_ = 0;
    CalibrationData calibration_data_;
};

}  // namespace motion

#endif  // CALIBRATION_ALGORITHM_H
