#pragma once

#include "trajectory_interpolator.h"
#include <vector>
#include <queue>
#include <algorithm>
#include <stdint.h>
#include <cmath>

/**
 * @file look_ahead_buffer.h
 * @brief Look-ahead trajectory buffer for predictive rendering
 *
 * Maintains 50ms of future trajectory for:
 * - Smooth curve rendering (preview of next moves)
 * - Speed optimization (calculate lighting, collision ahead of time)
 * - Frame skip tolerance (can skip 2-3 frames and still look smooth)
 * - Motion prediction (show where machine is heading)
 *
 * Architecture:
 * ┌─────────────────────────────────────┐
 * │ Teensy sends segments (10ms apart)  │
 * └──────────────┬──────────────────────┘
 *                │
 * ┌──────────────▼──────────────────────┐
 * │ Look-ahead Buffer (50ms)            │
 * │ Stores 5-6 future segments          │
 * │ Pre-computes trajectory curve       │
 * └──────────────┬──────────────────────┘
 *                │
 * ┌──────────────▼──────────────────────┐
 * │ Render Cache                        │
 * │ Pre-calculated polyline for ImGui   │
 * │ Updated every frame (16.67ms)       │
 * └──────────────┬──────────────────────┘
 *                │
 * ┌──────────────▼──────────────────────┐
 * │ ImGui Screen (60 FPS)               │
 * │ Displays smooth trajectory          │
 * │ Even if Teensy falls behind         │
 * └─────────────────────────────────────┘
 */

namespace motion {

/**
 * @class LookAheadBuffer
 * @brief Manages 50ms of future trajectory for smooth rendering
 *
 * Key features:
 * - Stores raw motion segments (10ms each)
 * - Converts to smooth trajectory points via interpolation
 * - Pre-renders polyline cache for fast ImGui drawing
 * - Handles time synchronization with render frame
 * - Predictive estimation when Teensy lags
 */
class LookAheadBuffer {
public:
    static constexpr uint32_t LOOK_AHEAD_MS = 50;    // 50ms future
    static constexpr uint32_t SEGMENT_DURATION_MS = 10;  // Each segment = 10ms
    static constexpr size_t MAX_SEGMENTS = 10;       // 100ms buffer internally

    /**
     * @brief Initialize buffer
     */
    LookAheadBuffer()
        : current_time_ms_(0),
          total_segments_buffered_(0),
          cache_valid_(false),
          interpolator_(InterpolationType::CATMULL_ROM)
    {
        segments_.reserve(MAX_SEGMENTS);
        cache_points_.reserve(100);  // Pre-render points for ImGui
    }

    /**
     * @brief Add motion segment to buffer
     *
     * Called from worker thread every 10ms when new segment received.
     * Non-blocking, immediately stores segment and invalidates cache.
     *
     * @param segment New MotionSegment to add
     * @param current_time_ms Current system time (for sync)
     */
    void addSegment(const TrajectoryPoint& segment, uint32_t current_time_ms) {
        current_time_ms_ = current_time_ms;

        if (segments_.size() >= MAX_SEGMENTS) {
            // Remove oldest segment when buffer full
            segments_.erase(segments_.begin());
        }

        segments_.push_back(segment);
        interpolator_.addPoint(segment);
        total_segments_buffered_++;
        cache_valid_ = false;  // Invalidate render cache
    }

    /**
     * @brief Update render cache for ImGui drawing
     *
     * Pre-renders trajectory curve into polyline suitable for
     * ImGui rendering. Should be called once per frame (every 16.67ms).
     *
     * Generates ~10-15 points per 50ms, resulting in smooth visual curve.
     *
     * @param render_time_ms Current render frame time
     * @return Number of points in cache (0 if insufficient data)
     */
    size_t updateRenderCache(uint32_t render_time_ms) {
        cache_points_.clear();

        if (segments_.size() < 2) {
            cache_valid_ = false;
            return 0;
        }

        uint32_t look_ahead_end = render_time_ms + LOOK_AHEAD_MS;

        // Generate cache points from render_time to look_ahead_end
        // Sample every 3-5ms for smooth curve (will have 10-15 points)
        uint32_t sample_interval_ms = 5;  // 5ms samples

        for (uint32_t t = render_time_ms; t <= look_ahead_end; t += sample_interval_ms) {
            int32_t z, c;
            if (interpolator_.getPositionAt(t, z, c)) {
                cache_points_.push_back({z, c, t});
            }
        }

        cache_valid_ = (cache_points_.size() > 2);
        return cache_points_.size();
    }

    /**
     * @brief Get render cache for ImGui drawing
     *
     * Returns pre-computed trajectory polyline for fast rendering.
     * Ready to use directly in ImDrawList::AddPolyline() or similar.
     *
     * @return Vector of (z, c, time) points
     */
    struct RenderPoint {
        int32_t z;
        int32_t c;
        uint32_t time_ms;
    };

    const std::vector<RenderPoint>& getRenderCache() const {
        return cache_points_;
    }

    /**
     * @brief Check if cache is valid (updated this frame)
     */
    bool isCacheValid() const {
        return cache_valid_;
    }

    /**
     * @brief Get current time and buffer depth
     */
    struct BufferStatus {
        uint32_t current_time_ms;
        size_t segments_buffered;
        uint32_t buffer_duration_ms;  // Time span of buffer
        size_t cache_points;
        bool cache_valid;
        double fill_ratio;            // 0.0 to 1.0
    };

    BufferStatus getStatus() const {
        uint32_t duration = 0;
        if (segments_.size() >= 2) {
            duration = segments_.back().time_ms - segments_.front().time_ms;
        }

        double fill = static_cast<double>(duration) / (MAX_SEGMENTS * SEGMENT_DURATION_MS);
        fill = std::clamp(fill, 0.0, 1.0);

        return {
            .current_time_ms = current_time_ms_,
            .segments_buffered = segments_.size(),
            .buffer_duration_ms = duration,
            .cache_points = cache_points_.size(),
            .cache_valid = cache_valid_,
            .fill_ratio = fill
        };
    }

    /**
     * @brief Predict next position if Teensy lags
     *
     * If segments run out but rendering continues, extrapolate
     * using last known velocity to avoid "snapping" during glitches.
     *
     * @param predict_ms How far ahead to predict
     * @param out_z Output Z position
     * @param out_c Output C position
     * @return true if prediction made (segments available)
     */
    bool predictPosition(
        uint32_t predict_ms,
        int32_t& out_z,
        int32_t& out_c
    ) const {
        if (segments_.empty()) {
            return false;
        }

        const auto& last = segments_.back();
        
        // Extrapolate using last velocity
        double dt_sec = predict_ms / 1000.0;
        double z_pred = last.position_z + last.velocity_z * dt_sec;
        double c_pred = last.position_c + last.velocity_c * dt_sec;

        out_z = static_cast<int32_t>(std::round(z_pred));
        out_c = static_cast<int32_t>(std::round(c_pred));
        return true;
    }

    /**
     * @brief Clear buffer (emergency stop, etc.)
     */
    void clear() {
        segments_.clear();
        cache_points_.clear();
        cache_valid_ = false;
        interpolator_.clear();
    }

    /**
     * @brief Get statistics for debugging
     */
    uint64_t getTotalSegmentsProcessed() const {
        return total_segments_buffered_;
    }

private:
    std::vector<TrajectoryPoint> segments_;
    std::vector<RenderPoint> cache_points_;
    uint32_t current_time_ms_;
    uint64_t total_segments_buffered_;
    bool cache_valid_;
    TrajectoryInterpolator interpolator_;
};

}  // namespace motion

#endif  // LOOK_AHEAD_BUFFER_H
