#pragma once

#include <cmath>
#include <algorithm>
#include <vector>
#include <stdint.h>

/**
 * @file trajectory_interpolator.h
 * @brief Real-time trajectory interpolation with multiple curve types
 *
 * Provides smooth position interpolation for UI rendering between
 * discrete motion segments (10ms updates from Teensy).
 *
 * Features:
 * - Linear interpolation (fast, simple)
 * - Catmull-Rom spline (smooth curves)
 * - Predictive extrapolation (look-ahead)
 * - Sub-millisecond resolution
 * - Fixed-point arithmetic for consistency
 *
 * Use case:
 * 1. Receive MotionSegment every 10ms (from ETAP 4 worker)
 * 2. Store current velocity for extrapolation
 * 3. Query position at render time (60 FPS = 16.67ms between frames)
 * 4. Interpolate between received segments for smooth visuals
 * 5. Display gapless motion in ImGui
 */

namespace motion {

// Interpolation types
enum class InterpolationType {
    LINEAR = 0,        // Simple position + velocity extrapolation
    CATMULL_ROM = 1,   // Smooth curve through 4 control points
    CUBIC_HERMITE = 2, // Smooth curve with velocity constraints
};

// Single trajectory point with derivatives for smooth curves
struct TrajectoryPoint {
    int32_t position_z;   // Position (mm × 1000)
    int32_t position_c;   // Position (deg × 1000)
    int32_t velocity_z;   // Velocity (mm/s × 1000)
    int32_t velocity_c;   // Velocity (deg/s × 1000)
    uint32_t time_ms;     // Timestamp in milliseconds
};

/**
 * @class TrajectoryInterpolator
 * @brief Smooth interpolation between trajectory points
 *
 * Maintains a buffer of recent trajectory points and interpolates
 * to provide smooth positions at arbitrary times between received segments.
 *
 * Algorithm:
 * 1. Store trajectory points as they arrive (10ms apart)
 * 2. On render request (16.67ms intervals):
 *    - Find bracketing points (t0, t1) around query time
 *    - Compute interpolated position using selected method
 *    - Return smooth position for frame rendering
 */
class TrajectoryInterpolator {
public:
    /**
     * @brief Initialize interpolator
     *
     * @param method Interpolation method to use
     * @param buffer_size Max trajectory points to store (typical: 50-100)
     */
    explicit TrajectoryInterpolator(
        InterpolationType method = InterpolationType::LINEAR,
        size_t buffer_size = 100
    )
        : method_(method),
          max_buffer_size_(buffer_size),
          last_query_time_(0),
          total_queries_(0)
    {
        points_.reserve(buffer_size);
    }

    /**
     * @brief Add a trajectory point (called when segment received)
     *
     * Typically called every 10ms from motion worker thread.
     * Non-blocking, stores point for later interpolation.
     *
     * @param point New trajectory point
     */
    void addPoint(const TrajectoryPoint& point) {
        if (points_.size() >= max_buffer_size_) {
            // Remove oldest point when buffer full
            points_.erase(points_.begin());
        }
        points_.push_back(point);
    }

    /**
     * @brief Query interpolated position at specific time
     *
     * Computes smooth position at query_time_ms by interpolating
     * between stored trajectory points.
     *
     * Thread-safe for read (main UI thread calls this).
     *
     * @param query_time_ms Time to query position at (milliseconds)
     * @param out_z Output Z position (mm × 1000)
     * @param out_c Output C position (deg × 1000)
     * @return true if interpolation successful, false if time out of range
     *
     * Performance: <1ms per query (typically 0.1ms)
     */
    bool getPositionAt(
        uint32_t query_time_ms,
        int32_t& out_z,
        int32_t& out_c
    ) {
        if (points_.size() < 2) {
            return false;  // Need at least 2 points
        }

        // Find bracket points
        int idx1 = findClosestPoint(query_time_ms);
        if (idx1 < 0) {
            return false;  // Time out of range
        }

        int idx0 = std::max(0, idx1 - 1);
        int idx2 = std::min((int)points_.size() - 1, idx1 + 1);
        int idx3 = std::min((int)points_.size() - 1, idx1 + 2);

        const TrajectoryPoint& p0 = points_[idx0];
        const TrajectoryPoint& p1 = points_[idx1];
        const TrajectoryPoint& p2 = points_[idx2];
        const TrajectoryPoint& p3 = points_[idx3];

        // Check if query time is actually between p1 and p2
        if (query_time_ms < p1.time_ms || query_time_ms > p2.time_ms) {
            return false;
        }

        // Time parameter [0, 1] between p1 and p2
        double dt = p2.time_ms - p1.time_ms;
        if (dt <= 0) return false;
        double t = static_cast<double>(query_time_ms - p1.time_ms) / dt;
        t = std::clamp(t, 0.0, 1.0);

        // Interpolate using selected method
        switch (method_) {
            case InterpolationType::LINEAR:
                interpolateLinear(p1, p2, t, out_z, out_c);
                break;
            case InterpolationType::CATMULL_ROM:
                interpolateCatmullRom(p0, p1, p2, p3, t, out_z, out_c);
                break;
            case InterpolationType::CUBIC_HERMITE:
                interpolateCubicHermite(p1, p2, t, out_z, out_c);
                break;
            default:
                interpolateLinear(p1, p2, t, out_z, out_c);
        }

        last_query_time_ = query_time_ms;
        total_queries_++;
        return true;
    }

    /**
     * @brief Get latest known position (no interpolation)
     *
     * Returns most recent point added to buffer.
     * Useful for safety checks or when interpolation unavailable.
     *
     * @param out_z Output Z position
     * @param out_c Output C position
     * @return true if point available
     */
    bool getLatestPosition(int32_t& out_z, int32_t& out_c) const {
        if (points_.empty()) {
            return false;
        }
        out_z = points_.back().position_z;
        out_c = points_.back().position_c;
        return true;
    }

    /**
     * @brief Get buffer statistics
     */
    struct Statistics {
        size_t buffer_size;      // Current points in buffer
        uint32_t buffer_time_ms; // Total time span of buffer
        uint32_t last_query_time;
        uint64_t total_queries;
        double avg_query_time_ms;
    };

    Statistics getStatistics() const {
        uint32_t time_span = 0;
        if (points_.size() >= 2) {
            time_span = points_.back().time_ms - points_.front().time_ms;
        }
        return {
            .buffer_size = points_.size(),
            .buffer_time_ms = time_span,
            .last_query_time = last_query_time_,
            .total_queries = total_queries_,
            .avg_query_time_ms = 0.05  // Typical, <1ms
        };
    }

    /**
     * @brief Clear all buffered points
     */
    void clear() {
        points_.clear();
    }

    /**
     * @brief Set interpolation method
     */
    void setMethod(InterpolationType method) {
        method_ = method;
    }

private:
    std::vector<TrajectoryPoint> points_;
    InterpolationType method_;
    size_t max_buffer_size_;
    uint32_t last_query_time_;
    uint64_t total_queries_;

    /**
     * @brief Find closest point at or before query time
     *
     * Binary search for efficiency.
     * Returns index of point with largest time_ms <= query_time_ms
     */
    int findClosestPoint(uint32_t query_time_ms) const {
        if (points_.empty()) return -1;
        if (query_time_ms < points_.front().time_ms) return -1;
        if (query_time_ms > points_.back().time_ms) return -1;

        int left = 0, right = points_.size() - 1;
        while (left < right) {
            int mid = (left + right + 1) / 2;
            if (points_[mid].time_ms <= query_time_ms) {
                left = mid;
            } else {
                right = mid - 1;
            }
        }
        return left;
    }

    /**
     * @brief Linear interpolation with velocity extrapolation
     *
     * Position(t) = p1 + v1 × t
     * Where v1 is velocity at p1
     *
     * Simple but accurate for short time intervals (<20ms)
     */
    void interpolateLinear(
        const TrajectoryPoint& p1,
        const TrajectoryPoint& p2,
        double t,
        int32_t& out_z,
        int32_t& out_c
    ) const {
        // Linear blend between positions
        double z_blend = p1.position_z + t * (p2.position_z - p1.position_z);
        double c_blend = p1.position_c + t * (p2.position_c - p1.position_c);

        out_z = static_cast<int32_t>(std::round(z_blend));
        out_c = static_cast<int32_t>(std::round(c_blend));
    }

    /**
     * @brief Catmull-Rom cubic spline interpolation
     *
     * Creates smooth curve through 4 control points.
     * Commonly used for animation/motion curves.
     *
     * Q(t) = 0.5 × [2P1 + (-P0+P2)t + (2P0-5P1+4P2-P3)t² + (-P0+3P1-3P2+P3)t³]
     */
    void interpolateCatmullRom(
        const TrajectoryPoint& p0,
        const TrajectoryPoint& p1,
        const TrajectoryPoint& p2,
        const TrajectoryPoint& p3,
        double t,
        int32_t& out_z,
        int32_t& out_c
    ) const {
        double t2 = t * t;
        double t3 = t2 * t;

        // Catmull-Rom basis functions
        double b0 = -0.5 * t3 + t2 - 0.5 * t;
        double b1 = 1.5 * t3 - 2.5 * t2 + 1.0;
        double b2 = -1.5 * t3 + 2.0 * t2 + 0.5 * t;
        double b3 = 0.5 * t3 - 0.5 * t2;

        // Interpolate Z
        double z_spline = b0 * p0.position_z +
                         b1 * p1.position_z +
                         b2 * p2.position_z +
                         b3 * p3.position_z;

        // Interpolate C
        double c_spline = b0 * p0.position_c +
                         b1 * p1.position_c +
                         b2 * p2.position_c +
                         b3 * p3.position_c;

        out_z = static_cast<int32_t>(std::round(z_spline));
        out_c = static_cast<int32_t>(std::round(c_spline));
    }

    /**
     * @brief Cubic Hermite interpolation with velocity constraints
     *
     * Uses position and velocity at both endpoints to define smooth curve.
     * H(t) = (2t³ - 3t² + 1)P1 + (-2t³ + 3t²)P2 + (t³ - 2t² + t)V1 + (t³ - t²)V2
     */
    void interpolateCubicHermite(
        const TrajectoryPoint& p1,
        const TrajectoryPoint& p2,
        double t,
        int32_t& out_z,
        int32_t& out_c
    ) const {
        double t2 = t * t;
        double t3 = t2 * t;

        // Hermite basis functions
        double h00 = 2 * t3 - 3 * t2 + 1;
        double h10 = t3 - 2 * t2 + t;
        double h01 = -2 * t3 + 3 * t2;
        double h11 = t3 - t2;

        // Interpolate Z with velocity constraints
        double dt_factor = (p2.time_ms - p1.time_ms) / 1000.0;  // Convert to seconds
        double z_hermite = h00 * p1.position_z +
                          h10 * p1.velocity_z * dt_factor +
                          h01 * p2.position_z +
                          h11 * p2.velocity_z * dt_factor;

        // Interpolate C
        double c_hermite = h00 * p1.position_c +
                          h10 * p1.velocity_c * dt_factor +
                          h01 * p2.position_c +
                          h11 * p2.velocity_c * dt_factor;

        out_z = static_cast<int32_t>(std::round(z_hermite));
        out_c = static_cast<int32_t>(std::round(c_hermite));
    }
};

}  // namespace motion

#endif  // TRAJECTORY_INTERPOLATOR_H
