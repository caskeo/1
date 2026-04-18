/*
 * src/common/serial_worker.h — Serial Writer/Reader worker threads
 * 
 * Two separate threads for non-blocking USB communication:
 * 1. SerialWriterWorker — writes MotionSegment packets to Teensy
 * 2. SerialReaderWorker — reads MachineStatus packets from Teensy
 * 
 * Features:
 * - THREAD_PRIORITY_HIGHEST for deterministic timing
 * - timeBeginPeriod(1) for 1ms Windows timer precision
 * - Automatic retry on CRC errors
 * - Diagnostic logging
 * - Graceful shutdown
 * 
 * Usage:
 *   ConcurrentMotionQueue commandQueue;
 *   ConcurrentStatusQueue statusQueue;
 *   SerialWriterWorker writer(port, commandQueue, statusQueue);
 *   SerialReaderWorker reader(port, statusQueue);
 *   
 *   writer.start();
 *   reader.start();
 *   
 *   // Send commands...
 *   commandQueue.push(motionPacket);
 *   
 *   writer.stop();
 *   reader.stop();
 * 
 * Version: 1.0 (ETAP 4)
 * Date: 18 апреля 2026
 */

#ifndef SERIAL_WORKER_H
#define SERIAL_WORKER_H

#include <thread>
#include <atomic>
#include <memory>
#include <chrono>
#include <windows.h>
#include "protocol.h"
#include "concurrent_queue.h"
#include "logger.h"

// ═════════════════════════════════════════════════════════════════════
// SerialWriterWorker — Sends MotionSegment packets
// ═════════════════════════════════════════════════════════════════════

class SerialWriterWorker {
public:
    struct Statistics {
        uint64_t packetsSent = 0;
        uint64_t crcErrors = 0;
        uint64_t writeTimeouts = 0;
        uint64_t totalBytesWritten = 0;
        uint32_t maxQueueDepth = 0;
        uint32_t avgLatencyMs = 0;  // Average time from enqueue to send
    };

    SerialWriterWorker(HANDLE comPort,
                      ConcurrentMotionQueue& commandQueue,
                      ConcurrentStatusQueue& statusQueue)
        : comPort_(comPort),
          commandQueue_(commandQueue),
          statusQueue_(statusQueue),
          thread_(),
          running_(false),
          stats_() {}

    ~SerialWriterWorker() {
        stop();
    }

    // Start the worker thread
    bool start() {
        if (running_.exchange(true)) {
            return false;  // Already running
        }

        try {
            thread_ = std::thread(&SerialWriterWorker::workerLoop, this);
            Logger::log("[SerialWriter] Thread started");
            return true;
        } catch (const std::exception& e) {
            Logger::log("[SerialWriter] Failed to start: " + std::string(e.what()));
            running_ = false;
            return false;
        }
    }

    // Stop the worker thread
    void stop() {
        if (!running_.exchange(false)) {
            return;  // Already stopped
        }

        if (thread_.joinable()) {
            thread_.join();
            Logger::log("[SerialWriter] Thread stopped");
        }
    }

    // Get statistics
    Statistics getStats() const {
        return stats_;
    }

    // Get current queue depth
    size_t getQueueDepth() const {
        return commandQueue_.size();
    }

private:
    HANDLE comPort_;
    ConcurrentMotionQueue& commandQueue_;
    ConcurrentStatusQueue& statusQueue_;
    std::thread thread_;
    std::atomic<bool> running_;
    Statistics stats_;

    static constexpr uint32_t MAX_RETRIES = 3;
    static constexpr uint32_t WRITE_TIMEOUT_MS = 50;

    void workerLoop() {
        // Set thread priority to HIGHEST (realtime-like for consistency)
        HANDLE currentThread = GetCurrentThread();
        if (!SetThreadPriority(currentThread, THREAD_PRIORITY_HIGHEST)) {
            Logger::log("[SerialWriter] Failed to set THREAD_PRIORITY_HIGHEST");
        } else {
            Logger::log("[SerialWriter] Set THREAD_PRIORITY_HIGHEST");
        }

        // Enable 1ms timer precision on Windows
        timeBeginPeriod(1);

        try {
            while (running_) {
                // Wait for packet with 100ms timeout
                auto packet = commandQueue_.pop(100);

                if (!packet) {
                    // No packet available, just continue
                    continue;
                }

                // Update max queue depth for diagnostics
                size_t depth = commandQueue_.size();
                if (depth > stats_.maxQueueDepth) {
                    stats_.maxQueueDepth = depth;
                }

                // Send packet with retry logic
                bool success = false;
                for (uint32_t retry = 0; retry < MAX_RETRIES; retry++) {
                    if (writeMotionSegment(packet->segment)) {
                        stats_.packetsSent++;
                        stats_.totalBytesWritten += sizeof(protocol::MotionSegment);

                        // Calculate latency
                        uint32_t nowMs = GetTickCount();
                        uint32_t latencyMs = (nowMs - packet->enqueueTimeMs) & 0xFFFFFFFF;
                        if (stats_.avgLatencyMs == 0) {
                            stats_.avgLatencyMs = latencyMs;
                        } else {
                            stats_.avgLatencyMs = (stats_.avgLatencyMs + latencyMs) / 2;
                        }

                        success = true;
                        break;
                    }

                    if (retry < MAX_RETRIES - 1) {
                        Sleep(10);  // Brief delay before retry
                    }
                }

                if (!success) {
                    Logger::log("[SerialWriter] Failed to send packet after " +
                               std::to_string(MAX_RETRIES) + " retries");
                }
            }
        } catch (const std::exception& e) {
            Logger::log("[SerialWriter] Exception in worker loop: " + std::string(e.what()));
        }

        timeEndPeriod(1);  // Restore timer precision
        Logger::log("[SerialWriter] Worker loop exited");
    }

    bool writeMotionSegment(const protocol::MotionSegment& segment) {
        if (comPort_ == INVALID_HANDLE_VALUE) {
            return false;
        }

        // Verify CRC before sending (shouldn't fail, but paranoid check)
        if (!protocol::verify_motion_segment(segment)) {
            stats_.crcErrors++;
            Logger::log("[SerialWriter] CRC error on motion segment (pre-send)");
            return false;
        }

        // Send the packet
        DWORD bytesWritten = 0;
        DWORD bytesToWrite = sizeof(protocol::MotionSegment);

        if (!WriteFile(comPort_, (void*)&segment, bytesToWrite, &bytesWritten, NULL)) {
            DWORD err = GetLastError();
            Logger::log("[SerialWriter] WriteFile failed: error " + std::to_string(err));
            stats_.writeTimeouts++;
            return false;
        }

        if (bytesWritten != bytesToWrite) {
            Logger::log("[SerialWriter] Partial write: " + std::to_string(bytesWritten) +
                       "/" + std::to_string(bytesToWrite) + " bytes");
            stats_.writeTimeouts++;
            return false;
        }

        return true;
    }
};

// ═════════════════════════════════════════════════════════════════════
// SerialReaderWorker — Reads MachineStatus packets
// ═════════════════════════════════════════════════════════════════════

class SerialReaderWorker {
public:
    struct Statistics {
        uint64_t packetsReceived = 0;
        uint64_t crcErrors = 0;
        uint64_t readTimeouts = 0;
        uint64_t totalBytesRead = 0;
        uint32_t lastAlarmCode = 0;
    };

    SerialReaderWorker(HANDLE comPort, ConcurrentStatusQueue& statusQueue)
        : comPort_(comPort),
          statusQueue_(statusQueue),
          thread_(),
          running_(false),
          stats_() {}

    ~SerialReaderWorker() {
        stop();
    }

    bool start() {
        if (running_.exchange(true)) {
            return false;
        }

        try {
            thread_ = std::thread(&SerialReaderWorker::workerLoop, this);
            Logger::log("[SerialReader] Thread started");
            return true;
        } catch (const std::exception& e) {
            Logger::log("[SerialReader] Failed to start: " + std::string(e.what()));
            running_ = false;
            return false;
        }
    }

    void stop() {
        if (!running_.exchange(false)) {
            return;
        }

        if (thread_.joinable()) {
            thread_.join();
            Logger::log("[SerialReader] Thread stopped");
        }
    }

    Statistics getStats() const {
        return stats_;
    }

    uint32_t getLastAlarmCode() const {
        return stats_.lastAlarmCode;
    }

private:
    HANDLE comPort_;
    ConcurrentStatusQueue& statusQueue_;
    std::thread thread_;
    std::atomic<bool> running_;
    Statistics stats_;

    static constexpr uint32_t READ_TIMEOUT_MS = 100;
    static constexpr uint32_t BUFFER_SIZE = 4096;

    void workerLoop() {
        // Set thread priority
        HANDLE currentThread = GetCurrentThread();
        if (!SetThreadPriority(currentThread, THREAD_PRIORITY_HIGHEST)) {
            Logger::log("[SerialReader] Failed to set THREAD_PRIORITY_HIGHEST");
        } else {
            Logger::log("[SerialReader] Set THREAD_PRIORITY_HIGHEST");
        }

        timeBeginPeriod(1);

        uint8_t buffer[BUFFER_SIZE];
        size_t bufferPos = 0;

        try {
            while (running_) {
                // Try to read more data
                DWORD bytesRead = 0;
                if (!ReadFile(comPort_, &buffer[bufferPos],
                             BUFFER_SIZE - bufferPos, &bytesRead, NULL)) {
                    DWORD err = GetLastError();
                    if (err != ERROR_TIMEOUT) {
                        Logger::log("[SerialReader] ReadFile failed: error " + std::to_string(err));
                    }
                    stats_.readTimeouts++;
                    Sleep(10);
                    continue;
                }

                if (bytesRead == 0) {
                    Sleep(10);
                    continue;
                }

                bufferPos += bytesRead;
                stats_.totalBytesRead += bytesRead;

                // Try to extract complete status packets (0xBB...0xCC)
                while (bufferPos >= sizeof(protocol::MachineStatus)) {
                    // Look for start marker 0xBB
                    size_t startPos = 0;
                    while (startPos < bufferPos && buffer[startPos] != 0xBB) {
                        startPos++;
                    }

                    if (startPos > 0) {
                        // Remove garbage before start marker
                        memmove(buffer, &buffer[startPos], bufferPos - startPos);
                        bufferPos -= startPos;
                    }

                    if (bufferPos < sizeof(protocol::MachineStatus)) {
                        break;  // Not enough data
                    }

                    // Try to parse packet
                    protocol::MachineStatus* status = (protocol::MachineStatus*)buffer;

                    // Verify markers and CRC
                    if (status->startMarker != 0xBB || status->endMarker != 0xCC) {
                        // Skip this byte and try again
                        memmove(buffer, &buffer[1], bufferPos - 1);
                        bufferPos--;
                        continue;
                    }

                    if (!protocol::verify_machine_status(*status)) {
                        Logger::log("[SerialReader] CRC error on status packet");
                        stats_.crcErrors++;
                        memmove(buffer, &buffer[1], bufferPos - 1);
                        bufferPos--;
                        continue;
                    }

                    // Valid packet! Add to queue
                    statusQueue_.push(*status);
                    stats_.packetsReceived++;
                    stats_.lastAlarmCode = status->alarmCode;

                    if (status->alarmCode != 0) {
                        Logger::log("[SerialReader] Alarm received: 0x" + 
                                   std::to_string(status->alarmCode));
                    }

                    // Remove packet from buffer
                    memmove(buffer, &buffer[sizeof(protocol::MachineStatus)],
                           bufferPos - sizeof(protocol::MachineStatus));
                    bufferPos -= sizeof(protocol::MachineStatus);
                }
            }
        } catch (const std::exception& e) {
            Logger::log("[SerialReader] Exception in worker loop: " + std::string(e.what()));
        }

        timeEndPeriod(1);
        Logger::log("[SerialReader] Worker loop exited");
    }
};

#endif // SERIAL_WORKER_H
