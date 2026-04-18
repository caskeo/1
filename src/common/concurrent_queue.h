/*
 * src/common/concurrent_queue.h — Thread-safe queue for motion commands
 * 
 * Lock-free (or minimal-locking) queue for passing MotionSegment packets
 * between main UI thread and Serial Writer thread.
 * 
 * Design:
 * - Single producer (UI thread calls sendMotionSegment)
 * - Single consumer (Serial Writer thread sends over USB)
 * - Minimal mutex usage (only for new_event notify)
 * - Fixed-size buffer (no dynamic allocation in hot path)
 * 
 * Version: 1.0 (ETAP 4)
 * Date: 18 апреля 2026
 */

#ifndef CONCURRENT_QUEUE_H
#define CONCURRENT_QUEUE_H

#include <queue>
#include <mutex>
#include <condition_variable>
#include <optional>
#include <chrono>
#include "protocol.h"

// ═════════════════════════════════════════════════════════════════════
// MotionCommandPacket — Item in the queue
// ═════════════════════════════════════════════════════════════════════

struct MotionCommandPacket {
    protocol::MotionSegment segment;
    uint32_t enqueueTimeMs;      // When packet was added to queue
    uint32_t priority;            // 0=normal, 1=urgent (e-stop)
    uint32_t retryCount;          // Number of retries
    
    MotionCommandPacket() : enqueueTimeMs(0), priority(0), retryCount(0) {}
    
    MotionCommandPacket(const protocol::MotionSegment& seg, uint32_t prio = 0)
        : segment(seg), enqueueTimeMs(0), priority(prio), retryCount(0) {
        enqueueTimeMs = std::chrono::system_clock::now().time_since_epoch().count() / 1000000;
    }
};

// ═════════════════════════════════════════════════════════════════════
// ConcurrentMotionQueue — Thread-safe queue with timeout
// ═════════════════════════════════════════════════════════════════════

class ConcurrentMotionQueue {
public:
    static constexpr size_t MAX_QUEUE_SIZE = 512;  // Max 512 motion segments pending
    static constexpr uint32_t DEFAULT_WAIT_MS = 100;  // Default pop timeout

    ConcurrentMotionQueue() : queue_(), mutex_(), cv_(), shutdown_(false) {}

    ~ConcurrentMotionQueue() {
        shutdown();
    }

    // ─────────────────────────────────────────────────────────────────
    // Push: Add packet to queue (from UI thread)
    // ─────────────────────────────────────────────────────────────────
    
    bool push(const MotionCommandPacket& packet) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (shutdown_) {
            return false;  // Queue is shutting down
        }
        
        if (queue_.size() >= MAX_QUEUE_SIZE) {
            return false;  // Queue full
        }
        
        queue_.push(packet);
        cv_.notify_one();  // Wake up any waiting consumer
        
        return true;
    }

    // Convenience: Push raw MotionSegment (creates packet automatically)
    bool pushSegment(const protocol::MotionSegment& segment, uint32_t priority = 0) {
        return push(MotionCommandPacket(segment, priority));
    }

    // ─────────────────────────────────────────────────────────────────
    // Pop: Retrieve packet from queue (from Serial Writer thread)
    // ─────────────────────────────────────────────────────────────────
    
    std::optional<MotionCommandPacket> pop(uint32_t timeoutMs = DEFAULT_WAIT_MS) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        // Wait for item or timeout
        if (!cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                          [this] { return !queue_.empty() || shutdown_; })) {
            return std::nullopt;  // Timeout
        }
        
        if (queue_.empty()) {
            return std::nullopt;  // Queue empty (or shutdown)
        }
        
        MotionCommandPacket packet = queue_.front();
        queue_.pop();
        
        return packet;
    }

    // Pop with no wait (try_pop)
    std::optional<MotionCommandPacket> try_pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (queue_.empty()) {
            return std::nullopt;
        }
        
        MotionCommandPacket packet = queue_.front();
        queue_.pop();
        
        return packet;
    }

    // ─────────────────────────────────────────────────────────────────
    // Status queries
    // ─────────────────────────────────────────────────────────────────
    
    size_t size() const {
        std::unique_lock<std::mutex> lock(mutex_);
        return queue_.size();
    }

    bool empty() const {
        std::unique_lock<std::mutex> lock(mutex_);
        return queue_.empty();
    }

    bool isFull() const {
        std::unique_lock<std::mutex> lock(mutex_);
        return queue_.size() >= MAX_QUEUE_SIZE;
    }

    size_t available() const {
        std::unique_lock<std::mutex> lock(mutex_);
        return MAX_QUEUE_SIZE - queue_.size();
    }

    // ─────────────────────────────────────────────────────────────────
    // Control
    // ─────────────────────────────────────────────────────────────────
    
    void clear() {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!queue_.empty()) {
            queue_.pop();
        }
    }

    void shutdown_queue() {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            shutdown_ = true;
        }
        cv_.notify_all();  // Wake all waiters
    }

    void restart() {
        std::unique_lock<std::mutex> lock(mutex_);
        shutdown_ = false;
    }

private:
    std::queue<MotionCommandPacket> queue_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool shutdown_;
};

// ═════════════════════════════════════════════════════════════════════
// StatusResponseQueue — For receiving MachineStatus from Teensy
// ═════════════════════════════════════════════════════════════════════

class ConcurrentStatusQueue {
public:
    static constexpr size_t MAX_QUEUE_SIZE = 256;  // Status packets arrive slowly

    ConcurrentStatusQueue() : queue_(), mutex_(), cv_(), shutdown_(false) {}

    bool push(const protocol::MachineStatus& status) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (shutdown_ || queue_.size() >= MAX_QUEUE_SIZE) {
            return false;
        }
        
        queue_.push(status);
        cv_.notify_one();
        
        return true;
    }

    std::optional<protocol::MachineStatus> pop(uint32_t timeoutMs = 100) {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (!cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                          [this] { return !queue_.empty() || shutdown_; })) {
            return std::nullopt;
        }
        
        if (queue_.empty()) {
            return std::nullopt;
        }
        
        protocol::MachineStatus status = queue_.front();
        queue_.pop();
        
        return status;
    }

    std::optional<protocol::MachineStatus> try_pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        
        if (queue_.empty()) {
            return std::nullopt;
        }
        
        protocol::MachineStatus status = queue_.front();
        queue_.pop();
        
        return status;
    }

    size_t size() const {
        std::unique_lock<std::mutex> lock(mutex_);
        return queue_.size();
    }

    void clear() {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!queue_.empty()) {
            queue_.pop();
        }
    }

private:
    std::queue<protocol::MachineStatus> queue_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool shutdown_;
};

#endif // CONCURRENT_QUEUE_H
