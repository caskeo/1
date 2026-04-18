/*
 * src/common/hardware_backend_v27.h — Updated HardwareBackend with threading
 * 
 * Now uses SerialWriterWorker and SerialReaderWorker for non-blocking I/O.
 * 
 * Key changes from v1:
 * - Uses ConcurrentMotionQueue for command buffering
 * - Uses ConcurrentStatusQueue for status buffering
 * - SerialWriterWorker runs in separate thread (THREAD_PRIORITY_HIGHEST)
 * - SerialReaderWorker runs in separate thread (THREAD_PRIORITY_HIGHEST)
 * - Main UI thread never blocks on serial I/O
 * - Diagnostic statistics available
 * 
 * Version: 2.7 (with ETAP 4 threading)
 * Date: 18 апреля 2026
 */

#ifndef HARDWARE_BACKEND_V27_H
#define HARDWARE_BACKEND_V27_H

#include "backend.h"
#include "concurrent_queue.h"
#include "serial_worker.h"
#include <windows.h>
#include <memory>

class HardwareBackendV27 : public Backend {
public:
    HardwareBackendV27() 
        : connected_(false),
          serialHandle_(INVALID_HANDLE_VALUE),
          commandQueue_(std::make_unique<ConcurrentMotionQueue>()),
          statusQueue_(std::make_unique<ConcurrentStatusQueue>()),
          writer_(nullptr),
          reader_(nullptr),
          lastStatus_(),
          alarmCode_(0),
          verboseLog_(false) {}

    virtual ~HardwareBackendV27() {
        shutdown();
    }

    // ─────────────────────────────────────────────────────────────────
    // Backend interface implementation
    // ─────────────────────────────────────────────────────────────────

    bool initialize(const std::string& port) override {
        if (connected_) {
            return true;  // Already connected
        }

        // Open serial port
        if (!openSerialPort(port)) {
            lastError_ = "Failed to open " + port;
            return false;
        }

        // Create and start worker threads
        try {
            writer_ = std::make_unique<SerialWriterWorker>(serialHandle_, *commandQueue_, *statusQueue_);
            reader_ = std::make_unique<SerialReaderWorker>(serialHandle_, *statusQueue_);

            if (!writer_->start()) {
                lastError_ = "Failed to start SerialWriterWorker";
                closeSerialPort();
                return false;
            }

            if (!reader_->start()) {
                lastError_ = "Failed to start SerialReaderWorker";
                writer_->stop();
                closeSerialPort();
                return false;
            }

            connected_ = true;
            addDiagnosticLog("[HW] Connected to " + port + " with worker threads");

            if (verboseLog_) {
                Logger::log("[HardwareBackendV27] Initialized on " + port);
            }

            return true;
        } catch (const std::exception& e) {
            lastError_ = std::string(e.what());
            closeSerialPort();
            return false;
        }
    }

    void shutdown() override {
        if (!connected_) {
            return;
        }

        connected_ = false;

        // Stop worker threads
        if (writer_) {
            writer_->stop();
        }
        if (reader_) {
            reader_->stop();
        }

        // Close serial port
        closeSerialPort();

        addDiagnosticLog("[HW] Backend shutdown");
    }

    bool isReady() const override {
        return connected_;
    }

    std::string getStatusString() const override {
        if (!connected_) {
            return "Disconnected";
        }

        std::ostringstream oss;
        oss << "Hardware: Z=" << (lastStatus_.xPosFeedback_mm_e3 / 1000.0) << "mm C="
            << (lastStatus_.cPosFeedback_deg_e3 / 1000.0) << "deg";
        return oss.str();
    }

    bool sendMotionSegment(const protocol::MotionSegment& segment) override {
        if (!connected_) {
            lastError_ = "Not connected";
            alarmCode_ = 10;  // CONNECTION_LOST
            return false;
        }

        // Verify segment
        if (!segment.isValid()) {
            lastError_ = "Invalid segment marker";
            alarmCode_ = 5;  // CRC_ERROR
            return false;
        }

        // Verify CRC
        if (!protocol::verify_motion_segment(segment)) {
            lastError_ = "CRC error on motion segment";
            alarmCode_ = 5;
            return false;
        }

        // Queue for async send (never blocks)
        if (!commandQueue_->push(MotionCommandPacket(segment))) {
            lastError_ = "Command queue full";
            alarmCode_ = 4;  // BUFFER_OVERFLOW
            return false;
        }

        alarmCode_ = 0;  // Clear error
        return true;
    }

    bool receiveStatus(protocol::MachineStatus& status) override {
        if (!connected_) {
            return false;
        }

        // Try to get latest status (non-blocking)
        auto packet = statusQueue_->try_pop();

        if (packet) {
            lastStatus_ = *packet;
            status = *packet;
            alarmCode_ = packet->alarmCode;
            return true;
        }

        // No new status, return last one we have
        status = lastStatus_;
        return false;  // But indicate no new data
    }

    void poll(float dt) override {
        if (!connected_) {
            return;
        }

        // Check for status updates
        auto packet = statusQueue_->try_pop();
        if (packet) {
            lastStatus_ = *packet;
            alarmCode_ = packet->alarmCode;

            if (verboseLog_) {
                std::ostringstream oss;
                oss << "[HW] Status: Z=" << (packet->xPosFeedback_mm_e3 / 1000.0)
                    << "mm C=" << (packet->cPosFeedback_deg_e3 / 1000.0) << "deg";
                addDiagnosticLog(oss.str());
            }
        }

        // Check for watchdog timeout from Teensy
        if (lastStatus_.alarmCode != 0) {
            if (alarmCode_ != lastStatus_.alarmCode) {
                alarmCode_ = lastStatus_.alarmCode;
                addDiagnosticLog("[HW] Alarm from Teensy: 0x" + 
                               std::to_string(alarmCode_));
            }
        }
    }

    void emergencyStop() override {
        addDiagnosticLog("[HW] Emergency stop triggered");
        // Create urgent e-stop segment
        protocol::MotionSegment estop{};
        estop.startMarker = 0xAA;
        estop.endMarker = 0xCC;
        estop.priority = 1;  // Urgent
        estop.durationMs = 100;
        protocol::set_crc_motion_segment(estop);
        
        commandQueue_->push(MotionCommandPacket(estop, 1));  // Priority 1
    }

    void clearError() override {
        alarmCode_ = 0;
        addDiagnosticLog("[HW] Error cleared");
    }

    std::string getLastError() const override {
        return lastError_;
    }

    std::vector<std::string> getDiagnosticLog() const override {
        return diagnosticLog_;
    }

    void clearDiagnosticLog() override {
        diagnosticLog_.clear();
    }

    void setVerboseLogging(bool enabled) override {
        verboseLog_ = enabled;
    }

    // ─────────────────────────────────────────────────────────────────
    // ETAP 4 specific: Thread statistics
    // ─────────────────────────────────────────────────────────────────

    struct ThreadStatistics {
        SerialWriterWorker::Statistics writer;
        SerialReaderWorker::Statistics reader;
        size_t commandQueueDepth;
        size_t statusQueueDepth;
    };

    ThreadStatistics getThreadStats() const {
        ThreadStatistics stats;
        if (writer_) {
            stats.writer = writer_->getStats();
            stats.commandQueueDepth = writer_->getQueueDepth();
        }
        if (reader_) {
            stats.reader = reader_->getStats();
        }
        if (statusQueue_) {
            stats.statusQueueDepth = statusQueue_->size();
        }
        return stats;
    }

    void printThreadStats() const {
        auto stats = getThreadStats();
        std::ostringstream oss;
        oss << "[HardwareBackendV27 Stats]\n"
            << "Writer: " << stats.writer.packetsSent << " packets, "
            << stats.writer.totalBytesWritten << " bytes, "
            << "avg latency " << stats.writer.avgLatencyMs << "ms, "
            << "max queue " << stats.writer.maxQueueDepth << "\n"
            << "Reader: " << stats.reader.packetsReceived << " packets, "
            << stats.reader.totalBytesRead << " bytes, "
            << "CRC errors " << stats.reader.crcErrors << "\n"
            << "Queues: cmd=" << stats.commandQueueDepth 
            << " status=" << stats.statusQueueDepth;
        Logger::log(oss.str());
    }

private:
    bool connected_;
    HANDLE serialHandle_;
    std::unique_ptr<ConcurrentMotionQueue> commandQueue_;
    std::unique_ptr<ConcurrentStatusQueue> statusQueue_;
    std::unique_ptr<SerialWriterWorker> writer_;
    std::unique_ptr<SerialReaderWorker> reader_;
    protocol::MachineStatus lastStatus_;
    uint16_t alarmCode_;
    bool verboseLog_;
    std::string lastError_;
    std::vector<std::string> diagnosticLog_;

    bool openSerialPort(const std::string& port) {
        HANDLE hComm = CreateFileA(
            port.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            NULL,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            NULL
        );

        if (hComm == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            Logger::log("[HardwareBackendV27] Failed to open " + port + 
                       ": error " + std::to_string(err));
            return false;
        }

        // Configure serial settings
        DCB dcb = {0};
        dcb.DCBlength = sizeof(dcb);

        if (!GetCommState(hComm, &dcb)) {
            CloseHandle(hComm);
            return false;
        }

        dcb.BaudRate = 115200;
        dcb.ByteSize = 8;
        dcb.StopBits = ONESTOPBIT;
        dcb.Parity = NOPARITY;
        dcb.fDsrSensitivity = FALSE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fDtrControl = DTR_CONTROL_DISABLE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;

        if (!SetCommState(hComm, &dcb)) {
            CloseHandle(hComm);
            return false;
        }

        // Set timeouts (non-blocking)
        COMMTIMEOUTS timeouts = {0};
        timeouts.ReadIntervalTimeout = 10;
        timeouts.ReadTotalTimeoutConstant = 0;
        timeouts.ReadTotalTimeoutMultiplier = 0;
        timeouts.WriteTotalTimeoutConstant = 0;
        timeouts.WriteTotalTimeoutMultiplier = 0;

        if (!SetCommTimeouts(hComm, &timeouts)) {
            CloseHandle(hComm);
            return false;
        }

        serialHandle_ = hComm;
        return true;
    }

    void closeSerialPort() {
        if (serialHandle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(serialHandle_);
            serialHandle_ = INVALID_HANDLE_VALUE;
        }
    }

    void addDiagnosticLog(const std::string& msg) {
        auto now = std::chrono::system_clock::now();
        auto time = std::chrono::system_clock::to_time_t(now);

        std::ostringstream oss;
        oss << "[" << std::put_time(std::localtime(&time), "%H:%M:%S") << "] " << msg;

        diagnosticLog_.push_back(oss.str());

        if (diagnosticLog_.size() > 1000) {
            diagnosticLog_.erase(diagnosticLog_.begin());
        }
    }
};

#endif // HARDWARE_BACKEND_V27_H
