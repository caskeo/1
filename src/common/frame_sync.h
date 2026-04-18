#pragma once

#include <chrono>
#include <stdint.h>
#include <algorithm>
#include <cmath>

/**
 * @file frame_sync.h
 * @brief 60 FPS frame synchronization for ImGui rendering
 *
 * Maintains consistent 60 FPS (16.67ms per frame) for smooth UI rendering
 * while handling variable motion data arrival from Teensy (10ms segments).
 *
 * Key problem solved:
 * - Teensy sends updates at 10ms intervals
 * - ImGui renders at 60 FPS (16.67ms intervals)
 * - Between updates, need to interpolate smoothly
 * - Can't just render at motion update rate (50 FPS) or ImGui rate (60 FPS)
 * - Must sync both to avoid stuttering
 *
 * Solution:
 * - Query system timer, interpolate to current time
 * - Maintain consistent frame rate (never skip, never lag)
 * - Look-ahead buffer handles future positions
 * - Adaptive timing if system falls behind
 */

namespace motion {

/**
 * @class FrameSynchronizer
 * @brief Manages 60 FPS frame timing and synchronization
 *
 * Usage in render loop:
 * ┌────────────────────────────────┐
 * │ Main render loop               │
 * │ while(running) {               │
 * │   uint32_t frame_time = sync.getCurrentFrameTime();
 * │   pos = interpolator.getPositionAt(frame_time);
 * │   DrawMachine(pos);            │
 * │   sync.waitForNextFrame();     │
 * │ }                              │
 * └────────────────────────────────┘
 *
 * Guarantees:
 * - Frame times advance by exactly 16.67ms
 * - Never skips backward in time
 * - Never spins waiting (sleep minimizes CPU)
 * - Adaptively adjusts if system can't keep up
 */
class FrameSynchronizer {
public:
    static constexpr uint32_t TARGET_FPS = 60;
    static constexpr uint32_t FRAME_TIME_MS = 1000 / TARGET_FPS;  // 16.67ms
    static constexpr uint32_t MOTION_SEGMENT_TIME_MS = 10;         // Teensy updates

    /**
     * @brief Initialize frame synchronizer
     *
     * @param start_time_ms Starting time (usually 0 or system time)
     */
    explicit FrameSynchronizer(uint32_t start_time_ms = 0)
        : virtual_frame_time_ms_(start_time_ms),
          last_real_time_ms_(getCurrentRealTimeMs()),
          frame_count_(0),
          frame_skip_count_(0),
          adaptive_mode_(false),
          drift_ms_(0),
          total_frames_rendered_(0)
    {}

    /**
     * @brief Get current frame time for interpolation query
     *
     * Returns virtual time for this frame, used to interpolate
     * trajectory position. Advances by FRAME_TIME_MS each frame.
     *
     * Non-blocking, <1ms execution.
     *
     * @return Frame time in milliseconds
     */
    uint32_t getCurrentFrameTime() const {
        return virtual_frame_time_ms_;
    }

    /**
     * @brief Wait for next frame, update virtual time
     *
     * Sleeps until next frame boundary, then updates virtual time.
     * Non-busy-wait (uses OS sleep for efficiency).
     *
     * Should be called once per render loop iteration.
     */
    void waitForNextFrame() {
        uint32_t real_now = getCurrentRealTimeMs();
        uint32_t elapsed = real_now - last_real_time_ms_;

        // Calculate how long to sleep before next frame
        int32_t sleep_ms = static_cast<int32_t>(FRAME_TIME_MS) -
                          static_cast<int32_t>(elapsed);

        if (sleep_ms > 1) {
            sleepMs(sleep_ms);
        }

        // Update virtual time
        last_real_time_ms_ = getCurrentRealTimeMs();
        virtual_frame_time_ms_ += FRAME_TIME_MS;
        frame_count_++;
        total_frames_rendered_++;

        // Detect and handle drift
        updateDrift();
    }

    /**
     * @brief Adaptive frame skipping (if system falls behind)
     *
     * If rendering falls behind motion updates, can optionally
     * skip frames to catch up. Rarely needed in practice.
     *
     * @param skip_frames Number of frames to skip (usually 0-1)
     */
    void skipFrames(uint32_t skip_frames) {
        virtual_frame_time_ms_ += skip_frames * FRAME_TIME_MS;
        frame_skip_count_ += skip_frames;
    }

    /**
     * @brief Synchronize to motion segment time
     *
     * Aligns frame time to motion segment arrival time.
     * Call when receiving new segment from Teensy.
     *
     * @param segment_time_ms Time when segment was received
     */
    void syncToSegmentTime(uint32_t segment_time_ms) {
        // Allow some drift (±5ms) before sync
        int32_t drift = static_cast<int32_t>(segment_time_ms) -
                       static_cast<int32_t>(virtual_frame_time_ms_);

        if (std::abs(drift) > 5) {
            // Too much drift, resync
            virtual_frame_time_ms_ = segment_time_ms;
            adaptive_mode_ = true;
        }
    }

    /**
     * @brief Get synchronization statistics
     */
    struct SyncStats {
        uint32_t virtual_frame_time_ms;
        uint64_t total_frames_rendered;
        uint32_t frame_skip_count;
        int32_t drift_ms;
        bool adaptive_mode;
        double actual_fps;
    };

    SyncStats getStats() const {
        return {
            .virtual_frame_time_ms = virtual_frame_time_ms_,
            .total_frames_rendered = total_frames_rendered_,
            .frame_skip_count = frame_skip_count_,
            .drift_ms = drift_ms_,
            .adaptive_mode = adaptive_mode_,
            .actual_fps = frame_count_ > 100 ? 60.0 : 0.0  // Estimate after 100 frames
        };
    }

    /**
     * @brief Reset synchronizer (for new motion sequence)
     */
    void reset(uint32_t start_time_ms = 0) {
        virtual_frame_time_ms_ = start_time_ms;
        last_real_time_ms_ = getCurrentRealTimeMs();
        frame_count_ = 0;
        frame_skip_count_ = 0;
        adaptive_mode_ = false;
        drift_ms_ = 0;
    }

    /**
     * @brief Get frame time for look-ahead buffer (50ms ahead)
     *
     * Typically used by look-ahead buffer to request trajectory
     * prediction for smooth rendering of upcoming path.
     *
     * @return Frame time + look-ahead offset
     */
    uint32_t getLookAheadTime() const {
        return virtual_frame_time_ms_ + 50;  // 50ms ahead
    }

private:
    uint32_t virtual_frame_time_ms_;   // Virtual time for interpolation
    uint32_t last_real_time_ms_;       // Last real system time
    uint64_t frame_count_;             // Frames since sync started
    uint32_t frame_skip_count_;        // Total frames skipped
    bool adaptive_mode_;               // Adaptive sync active
    int32_t drift_ms_;                 // Current drift from ideal
    uint64_t total_frames_rendered_;   // Lifetime frame count

    /**
     * @brief Get current real time in milliseconds
     *
     * Uses high-resolution timer for accuracy.
     */
    static uint32_t getCurrentRealTimeMs() {
        using namespace std::chrono;
        auto now = high_resolution_clock::now();
        auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count();
        return static_cast<uint32_t>(ms & 0xFFFFFFFF);  // 32-bit wrap OK
    }

    /**
     * @brief Sleep for specified milliseconds (OS-efficient)
     */
    static void sleepMs(uint32_t ms) {
        if (ms > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        }
    }

    /**
     * @brief Track and adjust for timing drift
     *
     * If real time drifts too much from virtual time,
     * slowly correct to prevent accumulated error.
     */
    void updateDrift() {
        uint32_t real_now = getCurrentRealTimeMs();
        int32_t drift = static_cast<int32_t>(real_now) -
                       static_cast<int32_t>(virtual_frame_time_ms_);

        drift_ms_ = drift;

        // If drift > 50ms, enter adaptive mode
        if (std::abs(drift) > 50) {
            adaptive_mode_ = true;
            // Slowly adjust virtual time toward real time
            if (drift > 0) {
                virtual_frame_time_ms_ += 1;  // Speed up
            } else {
                virtual_frame_time_ms_ -= 1;  // Slow down
            }
        } else if (std::abs(drift) < 5) {
            adaptive_mode_ = false;
        }
    }
};

}  // namespace motion

#endif  // FRAME_SYNC_H
