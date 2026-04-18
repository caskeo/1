// ─────────────────────────────────────────────────────────────────────
// backend.h — Abstract backend interface for unified SIM/HW architecture
// ─────────────────────────────────────────────────────────────────────
// АРХИТЕКТУРА: Одна Interface для обоих режимов (SIM + HW)
// Позволяет Machine класс работать единообразно независимо от режима
// Реализации: SimulationBackend (no hardware) и HardwareBackend (USB serial)
// ─────────────────────────────────────────────────────────────────────

#ifndef BACKEND_H
#define BACKEND_H

#include "protocol.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>

// Forward declaration to avoid circular includes
namespace serial_interface {
    class TeensyInterface;
}

// ─── Backend Interface (Abstract) ───────────────────────────────────
// Определяет API для взаимодействия с железом или симуляцией
// Machine класс НЕ ЗНАЕТ о реальности режима — работает через этот интерфейс

class Backend {
public:
    virtual ~Backend() = default;
    
    // ──────────────────────────────────────────────────────────────────
    // Lifecycle
    // ──────────────────────────────────────────────────────────────────
    
    /// Initialize backend (connect to hardware or create simulator)
    /// @param config Configuration string (e.g., port name "COM5" for HW, empty for SIM)
    /// @return true if initialization successful
    virtual bool initialize(const std::string& config = "") = 0;
    
    /// Shutdown backend (disconnect or cleanup)
    virtual void shutdown() = 0;
    
    /// Check if backend is ready/connected
    virtual bool isReady() const = 0;
    
    /// Get human-readable status (e.g., "Connected to COM5", "Simulating", "Disconnected")
    virtual std::string getStatusString() const = 0;
    
    // ──────────────────────────────────────────────────────────────────
    // Motion Commands
    // ──────────────────────────────────────────────────────────────────
    
    /// Send motion segment to backend
    /// @param segment Motion command (Z feed, C rotation, VFD frequency)
    /// @return true if sent/queued successfully
    virtual bool sendMotionSegment(const protocol::MotionSegment& segment) = 0;
    
    /// Receive status feedback from backend
    /// @param status Output: current machine state
    /// @return true if status available and valid
    virtual bool receiveStatus(protocol::MachineStatus& status) = 0;
    
    /// Poll backend (call every frame)
    /// Handles serial I/O, simulator updates, etc.
    /// @param dt Delta time in seconds
    virtual void poll(float dt) = 0;
    
    // ──────────────────────────────────────────────────────────────────
    // Emergency Commands
    // ──────────────────────────────────────────────────────────────────
    
    /// Emergency stop - immediately stop all axes
    virtual void emergencyStop() = 0;
    
    /// Clear error flags and resume operation
    virtual void clearError() = 0;
    
    // ──────────────────────────────────────────────────────────────────
    // Diagnostics
    // ──────────────────────────────────────────────────────────────────
    
    /// Get last error message
    virtual std::string getLastError() const = 0;
    
    /// Get diagnostic log entries
    /// @return Vector of timestamped log messages
    virtual std::vector<std::string> getDiagnosticLog() const = 0;
    
    /// Clear diagnostic log
    virtual void clearDiagnosticLog() = 0;
    
    /// Enable/disable verbose logging
    virtual void setVerboseLogging(bool enabled) = 0;
    
    // ──────────────────────────────────────────────────────────────────
    // Mode Detection
    // ──────────────────────────────────────────────────────────────────
    
    /// Check if this is a simulation backend (no real hardware)
    virtual bool isSimulation() const = 0;
    
    /// Get backend name for debugging
    virtual std::string getBackendName() const = 0;
};

// ─── Simulation Backend ──────────────────────────────────────────────
// Реализация для режима симуляции (no hardware)
// Имитирует движение механизма с реалистичными ускорениями

class SimulationBackend : public Backend {
public:
    SimulationBackend();
    virtual ~SimulationBackend() = default;
    
    bool initialize(const std::string& config = "") override;
    void shutdown() override;
    bool isReady() const override;
    std::string getStatusString() const override;
    
    bool sendMotionSegment(const protocol::MotionSegment& segment) override;
    bool receiveStatus(protocol::MachineStatus& status) override;
    void poll(float dt) override;
    
    void emergencyStop() override;
    void clearError() override;
    
    std::string getLastError() const override;
    std::vector<std::string> getDiagnosticLog() const override;
    void clearDiagnosticLog() override;
    void setVerboseLogging(bool enabled) override;
    
    bool isSimulation() const override { return true; }
    std::string getBackendName() const override { return "SimulationBackend"; }
    
    // ──────────────────────────────────────────────────────────────────
    // Simulation-specific controls
    // ──────────────────────────────────────────────────────────────────
    
    /// Set simulated motion speed multiplier (for visual debugging)
    void setSimulationSpeed(float multiplier) { simSpeed_ = multiplier; }
    
private:
    // Simulated state
    int32_t simZ_mm_e3_ = 0;           // Current Z position (mm * 1000)
    int32_t simC_deg_e3_ = 0;          // Current C position (deg * 1000)
    
    int32_t targetZ_mm_e3_ = 0;        // Target Z from current motion segment
    int32_t targetC_deg_e3_ = 0;       // Target C from current motion segment
    uint32_t segmentTime_ms_ = 0;      // Total duration of current segment
    uint32_t segmentElapsed_ms_ = 0;   // Elapsed time in current segment
    
    uint8_t lastSegmentId_ = 0;        // Echo back for sync
    uint8_t bufferFreeSlots_ = 255;    // Always full in simulation
    uint8_t alarmCode_ = 0;            // 0 = OK
    
    float simSpeed_ = 1.0f;            // Speed multiplier
    bool verboseLog_ = false;
    std::vector<std::string> diagnosticLog_;
    
    void interpolateMotion(float dt);
    void addDiagnosticLog(const std::string& msg);
};

// ─── Hardware Backend ────────────────────────────────────────────────
// Реализация для режима железа (real USB serial to Teensy)
// Управляет Serial I/O, обработкой пакетов, error recovery

class HardwareBackend : public Backend {
public:
    HardwareBackend();
    virtual ~HardwareBackend();
    
    bool initialize(const std::string& config = "") override;  // config = port name, e.g., "COM5"
    void shutdown() override;
    bool isReady() const override;
    std::string getStatusString() const override;
    
    bool sendMotionSegment(const protocol::MotionSegment& segment) override;
    bool receiveStatus(protocol::MachineStatus& status) override;
    void poll(float dt) override;
    
    void emergencyStop() override;
    void clearError() override;
    
    std::string getLastError() const override;
    std::vector<std::string> getDiagnosticLog() const override;
    void clearDiagnosticLog() override;
    void setVerboseLogging(bool enabled) override;
    
    bool isSimulation() const override { return false; }
    std::string getBackendName() const override { return "HardwareBackend"; }
    
    // ──────────────────────────────────────────────────────────────────
    // Hardware-specific diagnostics
    // ──────────────────────────────────────────────────────────────────
    
    /// Get serial port name
    std::string getPortName() const { return portName_; }
    
    /// Get number of packets sent/received
    size_t getPacketsSent() const { return packetsSent_; }
    size_t getPacketsReceived() const { return packetsReceived_; }
    size_t getCrcErrors() const { return crcErrors_; }
    
private:
    // Teensy interface
    std::unique_ptr<serial_interface::TeensyInterface> teensyInterface_;
    
    // Serial port state
    std::string portName_;
    void* serialHandle_ = nullptr;  // HANDLE (Windows)
    bool connected_ = false;
    
    // Packet buffering
    std::vector<uint8_t> rxBuffer_;
    std::vector<uint8_t> txBuffer_;
    
    // Protocol state
    uint8_t expectedSegmentId_ = 0;
    uint32_t watchdogTimer_ms_ = 0;
    
    // Statistics
    size_t packetsSent_ = 0;
    size_t packetsReceived_ = 0;
    size_t crcErrors_ = 0;
    
    bool verboseLog_ = false;
    std::string lastError_;
    std::vector<std::string> diagnosticLog_;
    
    // Internal methods
    bool openSerialPort(const std::string& port, int baudRate = 115200);
    void closeSerialPort();
    bool writeBytes(const uint8_t* data, size_t len);
    size_t readBytes(uint8_t* buffer, size_t maxLen);
    
    bool processIncomingData();
    void handleMotionSegmentAck();
    void handleStatusUpdate(const protocol::MachineStatus& status);
    
    void addDiagnosticLog(const std::string& msg);
};

// ─── Backend Factory ────────────────────────────────────────────────
// Helper to create appropriate backend based on configuration

namespace backend {
    /// Create simulation backend
    std::unique_ptr<Backend> createSimulation();
    
    /// Create hardware backend
    std::unique_ptr<Backend> createHardware(const std::string& portName = "");
    
    /// Auto-detect and create backend
    /// @param preferHardware If true, try to connect to hardware first, fallback to simulation
    /// @return Unique pointer to initialized backend
    std::unique_ptr<Backend> createAuto(bool preferHardware = true, const std::string& portHint = "");
}

#endif // BACKEND_H
