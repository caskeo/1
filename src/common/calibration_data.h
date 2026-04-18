#pragma once

#include <cstdint>
#include <array>
#include <algorithm>
#include <cmath>

/**
 * @file calibration_data.h
 * @brief Calibration data structures for EEPROM persistence
 *
 * Stores multi-point calibration data for Z and C axes with error correction.
 *
 * Calibration approach:
 * - 4 reference points per axis (corners + center of workspace)
 * - Store commanded vs actual position at each point
 * - Calculate polynomial error correction (degree 2)
 * - Apply corrections in real-time during motion
 * - Persist in EEPROM (survives power cycles)
 *
 * Memory layout: 256 bytes total (fits in single EEPROM page)
 * ┌──────────────┬──────────────┬───────────────┬─────────────────┐
 * │ Header (4B)  │ Z calib (50B) │ C calib (50B) │ Padding (152B)  │
 * └──────────────┴──────────────┴───────────────┴─────────────────┘
 */

namespace motion {

/**
 * @struct CalibrationPoint
 * @brief Single reference point (commanded vs actual position)
 *
 * Fixed-point format: position × 1000
 * e.g., 10.500 mm = 10500
 */
struct CalibrationPoint {
    int32_t commanded;  // Commanded position (mm × 1000)
    int32_t actual;     // Measured actual position (mm × 1000)
    uint16_t load_percent;  // Load at time of measurement (0-100)
    
    // Calculate error in this single point
    int32_t getError() const {
        return actual - commanded;
    }
};

/**
 * @struct AxisCalibration
 * @brief Calibration data for single axis (Z or C)
 *
 * Stores 4 reference points and polynomial coefficients
 * for error correction mapping.
 */
struct AxisCalibration {
    static constexpr int NUM_POINTS = 4;
    static constexpr int NUM_COEFFICIENTS = 3;  // Degree 2 polynomial
    
    // Reference points for calibration
    std::array<CalibrationPoint, NUM_POINTS> points;
    
    // Polynomial coefficients: error(x) = a0 + a1*x + a2*x^2
    std::array<double, NUM_COEFFICIENTS> error_poly_coeffs;
    
    // Quality metrics
    uint8_t calibration_count;  // How many times calibrated
    uint16_t max_error;         // Maximum error in last calibration (mm × 1000)
    uint16_t avg_error;         // Average error (mm × 1000)
    uint8_t valid_flag;         // 0xFF = valid, 0x00 = invalid
    
    /**
     * @brief Initialize calibration as invalid
     */
    void reset() {
        points = {};
        error_poly_coeffs = {};
        calibration_count = 0;
        max_error = 0;
        avg_error = 0;
        valid_flag = 0x00;
    }
    
    /**
     * @brief Finalize calibration after collecting all points
     *
     * Calculates polynomial coefficients from reference points
     * using least squares fitting.
     */
    void finalize() {
        if (calibration_count == 0) {
            valid_flag = 0x00;
            return;
        }
        
        // Fit polynomial through reference points
        fitPolynomial();
        
        // Calculate quality metrics
        calculateMetrics();
        
        valid_flag = (avg_error < 500) ? 0xFF : 0x00;  // Valid if < 0.5mm avg error
        calibration_count++;
    }
    
    /**
     * @brief Get error correction for position
     *
     * Uses polynomial: correction = a0 + a1*x + a2*x^2
     *
     * @param position Position in mm × 1000
     * @return Error correction in mm × 1000
     */
    int32_t getCorrection(int32_t position) const {
        if (valid_flag != 0xFF) {
            return 0;  // No correction if not calibrated
        }
        
        double x = position / 1000.0;  // Convert to mm
        double correction = 
            error_poly_coeffs[0] +
            error_poly_coeffs[1] * x +
            error_poly_coeffs[2] * x * x;
        
        return static_cast<int32_t>(correction * 1000.0);
    }
    
    /**
     * @brief Apply correction to commanded position
     *
     * @param commanded Commanded position (mm × 1000)
     * @return Corrected position (mm × 1000)
     */
    int32_t applyCorrectionToCommand(int32_t commanded) const {
        return commanded - getCorrection(commanded);
    }
    
    /**
     * @brief Fit degree-2 polynomial through reference points
     *
     * Uses least squares method to find best-fit polynomial.
     * Minimizes: Σ(error_i - poly(pos_i))^2
     */
    void fitPolynomial() {
        if (calibration_count == 0) return;
        
        // Use only first N valid points
        int n = 0;
        for (int i = 0; i < NUM_POINTS && n < 4; i++) {
            // Count points
            n++;
        }
        
        if (n < 2) {
            error_poly_coeffs = {};
            return;
        }
        
        // For simplicity, use Lagrange interpolation at 2 points
        // Better approach: full least squares, but this is good for 4 points
        
        // Calculate average position and error
        double avg_pos = 0, avg_err = 0;
        for (int i = 0; i < n; i++) {
            avg_pos += points[i].commanded / 1000.0;
            avg_err += points[i].getError() / 1000.0;
        }
        avg_pos /= n;
        avg_err /= n;
        
        // Calculate covariances
        double sum_xy = 0, sum_x2 = 0, sum_x3 = 0, sum_x4 = 0;
        double sum_ey = 0, sum_exy = 0;
        
        for (int i = 0; i < n; i++) {
            double x = (points[i].commanded / 1000.0) - avg_pos;
            double e = (points[i].getError() / 1000.0) - avg_err;
            
            sum_xy += x * e;
            sum_x2 += x * x;
            sum_x3 += x * x * x;
            sum_x4 += x * x * x * x;
            sum_ey += e;
            sum_exy += x * e;
        }
        
        // Solve 2×2 system for a1, a2
        double det = sum_x2 * sum_x4 - sum_x3 * sum_x3;
        if (std::abs(det) < 1e-10) {
            det = 1e-10;  // Avoid division by zero
        }
        
        error_poly_coeffs[1] = (sum_exy * sum_x4 - sum_xy * sum_x3) / det;
        error_poly_coeffs[2] = (sum_xy * sum_x3 - sum_exy * sum_x2) / det;
        error_poly_coeffs[0] = avg_err - error_poly_coeffs[1] * 0 - error_poly_coeffs[2] * 0;
    }
    
    /**
     * @brief Calculate quality metrics (max/avg error)
     */
    void calculateMetrics() {
        max_error = 0;
        avg_error = 0;
        
        int valid_count = 0;
        for (int i = 0; i < NUM_POINTS; i++) {
            int32_t error = points[i].getError();
            uint32_t abs_error = std::abs(error);
            
            if (abs_error > max_error) {
                max_error = abs_error;
            }
            avg_error += abs_error;
            valid_count++;
        }
        
        if (valid_count > 0) {
            avg_error /= valid_count;
        }
    }
    
    /**
     * @brief Check if calibration is valid
     */
    bool isValid() const {
        return valid_flag == 0xFF && calibration_count > 0;
    }
};

/**
 * @struct CalibrationData
 * @brief Complete calibration data for both axes
 *
 * Stored in EEPROM (256 bytes per page).
 * Includes header, Z calibration, C calibration, and padding.
 */
struct CalibrationData {
    // Header
    static constexpr uint32_t MAGIC_NUMBER = 0x54524342;  // "TRBC" (TubeBender Calibration)
    static constexpr uint8_t VERSION = 1;
    
    uint32_t magic;           // Magic number for validation
    uint8_t version;          // Calibration format version
    uint8_t reserved[3];      // Padding
    
    // Calibration data
    AxisCalibration z_axis;   // Z-axis calibration
    AxisCalibration c_axis;   // C-axis calibration (rotation, but same structure)
    
    // Padding and checksum
    uint8_t padding[64];      // Padding for future expansion
    uint16_t checksum;        // CRC16 over all calibration data
    uint8_t final_padding[2]; // Padding to align
    
    /**
     * @brief Initialize calibration as empty/invalid
     */
    void reset() {
        magic = MAGIC_NUMBER;
        version = VERSION;
        z_axis.reset();
        c_axis.reset();
        checksum = 0;
    }
    
    /**
     * @brief Calculate checksum over calibration data
     *
     * @return CRC16 checksum
     */
    uint16_t calculateChecksum() const {
        uint16_t crc = 0xFFFF;
        
        // Include magic, version
        const uint8_t* ptr = reinterpret_cast<const uint8_t*>(this);
        
        // Checksum over magic + version + z_calib + c_calib
        size_t bytes_to_check = 
            sizeof(magic) + 
            sizeof(version) + 
            sizeof(z_axis) + 
            sizeof(c_axis);
        
        for (size_t i = 0; i < bytes_to_check; i++) {
            crc ^= ptr[i];
            for (int j = 0; j < 8; j++) {
                if (crc & 0x0001) {
                    crc = (crc >> 1) ^ 0xA001;
                } else {
                    crc >>= 1;
                }
            }
        }
        
        return crc;
    }
    
    /**
     * @brief Validate calibration data
     *
     * Checks magic number and checksum.
     *
     * @return true if valid, false if corrupted
     */
    bool isValid() const {
        if (magic != MAGIC_NUMBER) return false;
        if (version != VERSION) return false;
        
        uint16_t calculated = calculateChecksum();
        return calculated == checksum;
    }
    
    /**
     * @brief Finalize both axes after calibration
     *
     * Calculates coefficients and updates checksum.
     */
    void finalize() {
        z_axis.finalize();
        c_axis.finalize();
        checksum = calculateChecksum();
    }
};

// Compile-time checks
static_assert(sizeof(CalibrationData) == 256, "CalibrationData must be 256 bytes for EEPROM page");
static_assert(sizeof(AxisCalibration) == 64, "AxisCalibration must fit EEPROM requirements");

}  // namespace motion

#endif  // CALIBRATION_DATA_H
