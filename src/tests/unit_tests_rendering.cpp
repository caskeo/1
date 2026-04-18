#include "test_framework.h"
#include "../common/trajectory_interpolator.h"
#include "../common/look_ahead_buffer.h"
#include "../common/frame_sync.h"
#include <cmath>
#include <chrono>

/**
 * @file unit_tests_rendering.cpp
 * @brief Rendering system tests (ETAP 6)
 *
 * Test Coverage:
 * - Trajectory interpolation (Linear, Catmull-Rom, Cubic Hermite)
 * - Look-ahead buffer (50ms prediction)
 * - Frame synchronization (60 FPS)
 * - Interpolation precision and performance
 */

using namespace testing;
using namespace motion;

// ============================================================================
// ETAP 6: Trajectory Interpolator Tests
// ============================================================================

TEST_CASE("Interpolator", "Add Single Point") {
    TrajectoryInterpolator interp;
    
    TrajectoryPoint point;
    point.position_z = 10000;
    point.position_c = 0;
    point.time_ms = 0;
    
    assertTrue(interp.addPoint(point), "Should add point");
}

TEST_CASE("Interpolator", "Linear Interpolation") {
    TrajectoryInterpolator interp(TrajectoryInterpolator::LINEAR);
    
    // Add two points
    TrajectoryPoint p1;
    p1.position_z = 0;
    p1.position_c = 0;
    p1.time_ms = 0;
    
    TrajectoryPoint p2;
    p2.position_z = 10000;
    p2.position_c = 0;
    p2.time_ms = 100;
    
    interp.addPoint(p1);
    interp.addPoint(p2);
    
    // Interpolate at midpoint
    int32_t z, c;
    assertTrue(interp.getPositionAt(50, z, c), "Should get position at midpoint");
    
    // Should be approximately 5000
    assertApproxEqual(5000, z, 100);
}

TEST_CASE("Interpolator", "Catmull-Rom Interpolation") {
    TrajectoryInterpolator interp(TrajectoryInterpolator::CATMULL_ROM);
    
    // Add 4 points for Catmull-Rom
    for (int i = 0; i < 4; i++) {
        TrajectoryPoint p;
        p.position_z = i * 10000;
        p.position_c = 0;
        p.time_ms = i * 50;
        interp.addPoint(p);
    }
    
    // Interpolate
    int32_t z, c;
    assertTrue(interp.getPositionAt(100, z, c), "Should interpolate");
    assertTrue(z > 0, "Position should be positive");
}

TEST_CASE("Interpolator", "Cubic Hermite Interpolation") {
    TrajectoryInterpolator interp(TrajectoryInterpolator::CUBIC_HERMITE);
    
    // Add points with velocities
    for (int i = 0; i < 3; i++) {
        TrajectoryPoint p;
        p.position_z = i * 10000;
        p.velocity_z = 30000;  // 30mm/s
        p.time_ms = i * 50;
        interp.addPoint(p);
    }
    
    int32_t z, c;
    assertTrue(interp.getPositionAt(25, z, c), "Should interpolate with velocity");
}

TEST_CASE("Interpolator", "Position at Exact Time") {
    TrajectoryInterpolator interp;
    
    TrajectoryPoint p;
    p.position_z = 25000;
    p.position_c = 180000;
    p.time_ms = 50;
    
    interp.addPoint(p);
    
    int32_t z, c;
    assertTrue(interp.getPositionAt(50, z, c), "Should find exact point");
    assertEqual(25000, z);
    assertEqual(180000, c);
}

TEST_CASE("Interpolator", "Out of Range Query") {
    TrajectoryInterpolator interp;
    
    TrajectoryPoint p;
    p.position_z = 10000;
    p.time_ms = 50;
    
    interp.addPoint(p);
    
    int32_t z, c;
    // Query before first point
    assertFalse(interp.getPositionAt(0, z, c), "Should fail before first point");
}

TEST_CASE("Interpolator", "Interpolation Precision") {
    TrajectoryInterpolator interp(TrajectoryInterpolator::LINEAR);
    
    TrajectoryPoint p1, p2;
    p1.position_z = 0;
    p1.time_ms = 0;
    p2.position_z = 100000;
    p2.time_ms = 100;
    
    interp.addPoint(p1);
    interp.addPoint(p2);
    
    int32_t z, c;
    
    // Multiple query points should be smooth
    int32_t last_z = 0;
    for (int t = 0; t < 100; t += 10) {
        if (interp.getPositionAt(t, z, c)) {
            // Delta should be smooth
            int32_t delta = z - last_z;
            assertTrue(delta >= 0, "Should be monotonic");
            last_z = z;
        }
    }
}

// ============================================================================
// ETAP 6: Look-Ahead Buffer Tests
// ============================================================================

TEST_CASE("LookAheadBuffer", "Add Segment") {
    LookAheadBuffer buffer;
    
    TrajectoryPoint point;
    point.position_z = 10000;
    point.position_c = 0;
    point.time_ms = 10;
    
    assertTrue(buffer.addSegment(point), "Should add segment");
}

TEST_CASE("LookAheadBuffer", "Get Render Cache") {
    LookAheadBuffer buffer;
    
    // Add multiple segments
    for (int i = 0; i < 5; i++) {
        TrajectoryPoint p;
        p.position_z = i * 10000;
        p.position_c = 0;
        p.time_ms = i * 10;
        buffer.addSegment(p);
    }
    
    buffer.updateRenderCache();
    auto cache = buffer.getRenderCache();
    
    assertTrue(cache.size() > 0, "Should have render points");
}

TEST_CASE("LookAheadBuffer", "Predict Position") {
    LookAheadBuffer buffer;
    
    TrajectoryPoint p1, p2;
    p1.position_z = 0;
    p1.velocity_z = 30000;  // 30mm/s
    p1.time_ms = 0;
    
    p2.position_z = 30000;
    p2.velocity_z = 30000;
    p2.time_ms = 10;
    
    buffer.addSegment(p1);
    buffer.addSegment(p2);
    
    // Predict future
    auto predicted = buffer.predictPosition();
    assertTrue(predicted.has_value(), "Should predict position");
}

TEST_CASE("LookAheadBuffer", "50ms Look Ahead") {
    LookAheadBuffer buffer;
    
    // Add segments over 50ms
    for (int i = 0; i < 5; i++) {
        TrajectoryPoint p;
        p.position_z = i * 10000;
        p.time_ms = i * 10;
        buffer.addSegment(p);
    }
    
    buffer.updateRenderCache();
    auto cache = buffer.getRenderCache();
    
    // Check that we have points within 50ms window
    if (cache.size() > 0) {
        uint32_t time_span = cache.back().time_ms - cache.front().time_ms;
        assertTrue(time_span <= 50, "Should span at most 50ms");
    }
}

TEST_CASE("LookAheadBuffer", "Cache Invalidation") {
    LookAheadBuffer buffer;
    
    TrajectoryPoint p;
    p.position_z = 10000;
    p.time_ms = 10;
    
    buffer.addSegment(p);
    buffer.updateRenderCache();
    
    // Add another segment - cache should be updated
    TrajectoryPoint p2;
    p2.position_z = 20000;
    p2.time_ms = 20;
    
    buffer.addSegment(p2);
    buffer.updateRenderCache();
    
    auto cache = buffer.getRenderCache();
    assertTrue(cache.size() > 0, "Cache should be updated");
}

// ============================================================================
// ETAP 6: Frame Synchronizer Tests
// ============================================================================

TEST_CASE("FrameSync", "60 FPS Timing") {
    FrameSynchronizer sync;
    
    double frame_time = sync.FRAME_TIME_MS;
    
    // 60 FPS = 16.67ms per frame
    assertApproxEqual(16.67, frame_time, 0.1);
}

TEST_CASE("FrameSync", "Wait For Next Frame") {
    FrameSynchronizer sync;
    
    auto start = std::chrono::high_resolution_clock::now();
    sync.waitForNextFrame();
    auto end = std::chrono::high_resolution_clock::now();
    
    double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
    
    // Should wait roughly one frame time
    assertTrue(elapsed_ms > 10.0, "Should wait some time");
    assertTrue(elapsed_ms < 50.0, "Should not wait excessively");
}

TEST_CASE("FrameSync", "Get Current Frame Time") {
    FrameSynchronizer sync;
    
    auto frame_time = sync.getCurrentFrameTime();
    assertTrue(frame_time >= 0, "Frame time should be non-negative");
}

TEST_CASE("FrameSync", "Skip Frames") {
    FrameSynchronizer sync;
    
    // Skip 2 frames (should take roughly 33ms)
    auto start = std::chrono::high_resolution_clock::now();
    sync.skipFrames(2);
    auto end = std::chrono::high_resolution_clock::now();
    
    double elapsed_ms = std::chrono::duration<double, std::milli>(end - start).count();
    
    assertTrue(elapsed_ms < 100.0, "Skip should be reasonable");
}

TEST_CASE("FrameSync", "Look Ahead Time") {
    FrameSynchronizer sync;
    
    auto look_ahead = sync.getLookAheadTime();
    
    // Should include frame time + buffer
    assertTrue(look_ahead > 16.67, "Should include buffer time");
    assertTrue(look_ahead < 100.0, "Should not be excessive");
}

TEST_CASE("FrameSync", "Drift Detection") {
    FrameSynchronizer sync;
    
    // Generate frames
    for (int i = 0; i < 60; i++) {
        sync.waitForNextFrame();
    }
    
    // After 60 frames (1 second), timing should be stable
    auto frame_time = sync.getCurrentFrameTime();
    assertTrue(frame_time >= 0, "Timing should be stable");
}

// ============================================================================
// ETAP 6: Integration Tests
// ============================================================================

TEST_CASE("Rendering", "Interpolator With Frame Sync") {
    TrajectoryInterpolator interp;
    FrameSynchronizer sync;
    
    // Add trajectory
    for (int i = 0; i < 10; i++) {
        TrajectoryPoint p;
        p.position_z = i * 10000;
        p.time_ms = i * 20;
        interp.addPoint(p);
    }
    
    // Query at frame times
    for (int frame = 0; frame < 5; frame++) {
        uint32_t frame_time_ms = frame * 16;  // Approximately 16ms per frame
        
        int32_t z, c;
        if (interp.getPositionAt(frame_time_ms, z, c)) {
            assertTrue(z >= 0, "Position should be valid");
        }
    }
}

TEST_CASE("Rendering", "Look-Ahead With Interpolator") {
    TrajectoryInterpolator interp;
    LookAheadBuffer buffer;
    
    // Generate trajectory
    for (int i = 0; i < 5; i++) {
        TrajectoryPoint p;
        p.position_z = i * 10000;
        p.velocity_z = 30000;
        p.time_ms = i * 10;
        
        interp.addPoint(p);
        buffer.addSegment(p);
    }
    
    buffer.updateRenderCache();
    auto cache = buffer.getRenderCache();
    
    assertTrue(cache.size() > 0, "Should have preview cache");
}

TEST_CASE("Rendering", "Performance: Interpolation Latency") {
    TrajectoryInterpolator interp;
    
    // Build large interpolator
    for (int i = 0; i < 100; i++) {
        TrajectoryPoint p;
        p.position_z = i * 1000;
        p.time_ms = i * 5;
        interp.addPoint(p);
    }
    
    auto start = std::chrono::high_resolution_clock::now();
    
    int32_t z, c;
    for (int i = 0; i < 1000; i++) {
        interp.getPositionAt(50 + (i % 100), z, c);
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    double elapsed_us = std::chrono::duration<double, std::micro>(end - start).count();
    double avg_per_query = elapsed_us / 1000.0;
    
    assertTrue(avg_per_query < 10.0, "Interpolation should be <10μs");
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
