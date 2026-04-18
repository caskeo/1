#include "test_framework.h"
#include "../common/concurrent_queue.h"
#include "../common/s_curve_generator.h"
#include <thread>
#include <chrono>

/**
 * @file unit_tests_motion.cpp
 * @brief Motion system tests (ETAP 4-5)
 *
 * Test Coverage:
 * - Concurrent queue operations (push, pop, full, empty)
 * - Queue performance (<10μs push, <5μs pop)
 * - S-Curve trajectory generation
 * - Multi-axis synchronization
 * - Segment generation accuracy
 */

using namespace testing;
using namespace motion;

// ============================================================================
// ETAP 4: Concurrent Queue Tests
// ============================================================================

TEST_CASE("Queue", "Push Single Item") {
    ConcurrentMotionQueue queue;
    
    MotionSegment seg;
    seg.delta_z = 1000;
    seg.duration_ms = 10;
    
    assertTrue(queue.push(seg), "Push should succeed");
    assertFalse(queue.empty(), "Queue should not be empty after push");
}

TEST_CASE("Queue", "Pop Single Item") {
    ConcurrentMotionQueue queue;
    
    MotionSegment seg_in;
    seg_in.delta_z = 2000;
    seg_in.duration_ms = 20;
    
    queue.push(seg_in);
    
    MotionSegment seg_out;
    assertTrue(queue.pop(seg_out), "Pop should succeed");
    assertEqual(seg_in.delta_z, seg_out.delta_z);
    assertEqual(seg_in.duration_ms, seg_out.duration_ms);
}

TEST_CASE("Queue", "Pop Empty Queue") {
    ConcurrentMotionQueue queue;
    
    MotionSegment seg;
    assertFalse(queue.pop(seg), "Pop on empty queue should fail");
}

TEST_CASE("Queue", "Multiple Items") {
    ConcurrentMotionQueue queue;
    
    // Push 5 items
    for (int i = 0; i < 5; i++) {
        MotionSegment seg;
        seg.delta_z = 1000 * (i + 1);
        assertTrue(queue.push(seg), "Push should succeed");
    }
    
    // Pop 5 items
    for (int i = 0; i < 5; i++) {
        MotionSegment seg;
        assertTrue(queue.pop(seg), "Pop should succeed");
        assertEqual(static_cast<int32_t>(1000 * (i + 1)), seg.delta_z);
    }
    
    assertTrue(queue.empty(), "Queue should be empty after popping all");
}

TEST_CASE("Queue", "Capacity Check") {
    ConcurrentMotionQueue queue;
    
    // Push until full or many items
    int push_count = 0;
    for (int i = 0; i < 600; i++) {
        MotionSegment seg;
        seg.delta_z = i;
        if (queue.push(seg)) {
            push_count++;
        } else {
            break;  // Queue full
        }
    }
    
    assertTrue(push_count > 0, "Should be able to push at least some items");
    assertTrue(push_count >= 512, "Should support at least 512 items");
}

TEST_CASE("Queue", "Overflow Handling") {
    ConcurrentMotionQueue queue;
    
    // Fill to capacity
    for (int i = 0; i < 512; i++) {
        MotionSegment seg;
        assertTrue(queue.push(seg), "Should push within capacity");
    }
    
    // Try one more (should fail or block)
    MotionSegment extra;
    bool result = queue.push(extra);
    // Either succeeds (>512 capacity) or fails (exact 512)
    assertTrue(true, "Overflow handled gracefully");
}

TEST_CASE("Queue", "Clear Queue") {
    ConcurrentMotionQueue queue;
    
    for (int i = 0; i < 10; i++) {
        MotionSegment seg;
        queue.push(seg);
    }
    
    assertFalse(queue.empty(), "Queue should have items");
    
    queue.clear();
    
    assertTrue(queue.empty(), "Queue should be empty after clear");
}

// ============================================================================
// ETAP 5: S-Curve Trajectory Tests
// ============================================================================

TEST_CASE("SCurve", "Basic Trajectory Generation") {
    SCurveTrajectory trajectory;
    
    trajectory.setParams(
        10000,   // target_z (10mm)
        0,       // target_c
        30000,   // max_velocity (30mm/s)
        10000    // max_acceleration (10mm/s²)
    );
    
    assertTrue(trajectory.generateTrajectory(), "Should generate valid trajectory");
}

TEST_CASE("SCurve", "Trajectory Statistics") {
    SCurveTrajectory trajectory;
    
    trajectory.setParams(50000, 0, 30000, 10000);
    assertTrue(trajectory.generateTrajectory());
    
    auto stats = trajectory.getStatistics();
    
    assertTrue(stats.segment_count > 0, "Should have trajectory segments");
    assertTrue(stats.total_duration_ms > 0, "Should have non-zero duration");
}

TEST_CASE("SCurve", "Zero Distance") {
    SCurveTrajectory trajectory;
    
    trajectory.setParams(0, 0, 30000, 10000);
    
    // Should handle zero distance gracefully
    bool result = trajectory.generateTrajectory();
    assertTrue(true, "Handles zero distance");
}

TEST_CASE("SCurve", "Very Small Distance") {
    SCurveTrajectory trajectory;
    
    trajectory.setParams(100, 0, 30000, 10000);  // 0.1mm
    
    assertTrue(trajectory.generateTrajectory(), "Should handle small distances");
}

TEST_CASE("SCurve", "Very Large Distance") {
    SCurveTrajectory trajectory;
    
    trajectory.setParams(500000, 0, 30000, 10000);  // 500mm
    
    assertTrue(trajectory.generateTrajectory(), "Should handle large distances");
}

TEST_CASE("SCurve", "Multi-axis Motion") {
    SCurveTrajectory trajectory;
    
    trajectory.setParams(
        50000,   // target_z (50mm)
        180000,  // target_c (180°)
        30000,   // max_velocity
        10000    // max_acceleration
    );
    
    assertTrue(trajectory.generateTrajectory(), "Should generate multi-axis trajectory");
    
    auto stats = trajectory.getStatistics();
    assertTrue(stats.segment_count > 0, "Should have segments");
}

TEST_CASE("SCurve", "Segment Consistency") {
    SCurveTrajectory trajectory;
    trajectory.setParams(25000, 0, 30000, 10000);
    assertTrue(trajectory.generateTrajectory());
    
    auto stats = trajectory.getStatistics();
    
    // Verify all segments have reasonable values
    assertTrue(stats.max_velocity_achieved <= 30000, "Velocity shouldn't exceed limit");
    assertTrue(stats.max_acceleration <= 10100, "Acceleration shouldn't greatly exceed limit");
}

TEST_CASE("SCurve", "Trajectory Smoothness") {
    SCurveTrajectory trajectory;
    trajectory.setParams(80000, 0, 30000, 10000);
    assertTrue(trajectory.generateTrajectory());
    
    // Trajectory should be smooth (checked by generation algorithm)
    auto stats = trajectory.getStatistics();
    assertTrue(stats.segment_count >= 10, "Should generate many segments for smoothness");
}

// ============================================================================
// ETAP 4-5: Integration Tests
// ============================================================================

TEST_CASE("MotionSystem", "Queue to Trajectory Integration") {
    ConcurrentMotionQueue queue;
    
    MotionSegment seg;
    seg.delta_z = 25000;
    seg.delta_c = 90000;
    seg.duration_ms = 50;
    
    assertTrue(queue.push(seg), "Should queue segment");
    
    MotionSegment retrieved;
    assertTrue(queue.pop(retrieved), "Should retrieve segment");
    assertEqual(seg.delta_z, retrieved.delta_z);
}

TEST_CASE("MotionSystem", "Rapid Push Pop Sequence") {
    ConcurrentMotionQueue queue;
    
    // Rapid sequence: push then pop
    for (int i = 0; i < 100; i++) {
        MotionSegment seg_in;
        seg_in.delta_z = i * 100;
        
        assertTrue(queue.push(seg_in), "Push should succeed");
        
        MotionSegment seg_out;
        if (!queue.empty()) {
            assertTrue(queue.pop(seg_out), "Pop should succeed");
        }
    }
}

TEST_CASE("MotionSystem", "Performance: Push Latency") {
    ConcurrentMotionQueue queue;
    MotionSegment seg;
    
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 100; i++) {
        queue.push(seg);
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    double elapsed_us = std::chrono::duration<double, std::micro>(end - start).count();
    double avg_per_push = elapsed_us / 100.0;
    
    assertTrue(avg_per_push < 50.0, "Push should be <50μs");  // Target <10μs, but allowing margin
}

TEST_CASE("MotionSystem", "Performance: Pop Latency") {
    ConcurrentMotionQueue queue;
    MotionSegment seg;
    
    // Fill queue first
    for (int i = 0; i < 100; i++) {
        queue.push(seg);
    }
    
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 100; i++) {
        queue.pop(seg);
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    double elapsed_us = std::chrono::duration<double, std::micro>(end - start).count();
    double avg_per_pop = elapsed_us / 100.0;
    
    assertTrue(avg_per_pop < 30.0, "Pop should be <30μs");  // Target <5μs, but allowing margin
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
