// ─────────────────────────────────────────────────────────────────────
// backend.cpp — Backend interface implementations
// ─────────────────────────────────────────────────────────────────────

#include "backend.h"
#include "../io/serial_interface.h"
#include "../core/logger.h"
#include <cmath>
#include <sstream>
#include <iomanip>
#include <chrono>

using namespace serial_interface;

// ═════════════════════════════════════════════════════════════════════
// SimulationBackend — Simulation Mode (No Real Hardware)
// ═════════════════════════════════════════════════════════════════════

SimulationBackend::SimulationBackend() {
    // Initialize simulated position at zero
    simZ_mm_e3_ = 0;
    simC_deg_e3_ = 0;
    targetZ_mm_e3_ = 0;
    targetC_deg_e3_ = 0;
    segmentTime_ms_ = 0;
    segmentElapsed_ms_ = 0;
    lastSegmentId_ = 0;
    bufferFreeSlots_ = 255;
    alarmCode_ = 0;
}

bool SimulationBackend::initialize(const std::string& config) {
    // Simulation doesn't need configuration
    // (config is ignored, but could be used for loading preset scenarios)
    
    addDiagnosticLog("[SIM] Backend initialized");
    if (verboseLog_) {
        Logger::log("[SimulationBackend] Initialized");
    }
    return true;
}

void SimulationBackend::shutdown() {
    addDiagnosticLog("[SIM] Backend shutdown");
    if (verboseLog_) {
        Logger::log("[SimulationBackend] Shutdown");
    }
}

bool SimulationBackend::isReady() const {
    return true;  // Simulation is always ready
}

std::string SimulationBackend::getStatusString() const {
    std::ostringstream oss;
    oss << "Simulation: Z=" << (simZ_mm_e3_ / 1000.0) << "mm C=" 
        << (simC_deg_e3_ / 1000.0) << "deg Speed=" << simSpeed_ << "x";
    return oss.str();
}

bool SimulationBackend::sendMotionSegment(const protocol::MotionSegment& segment) {
    // Validate segment
    if (!segment.isValid()) {
        addDiagnosticLog("[SIM] Invalid segment marker");
        alarmCode_ = 5;  // CRC_ERROR
        return false;
    }
    
    // Verify CRC
    if (!protocol::verify_motion_segment(segment)) {
        addDiagnosticLog("[SIM] CRC error on motion segment");
        alarmCode_ = 5;  // CRC_ERROR
        return false;
    }
    
    // Accept the segment
    lastSegmentId_ = segment.segmentId;
    targetZ_mm_e3_ = simZ_mm_e3_ + segment.deltaZ_mm_e3;  // Set target for interpolation
    targetC_deg_e3_ = simC_deg_e3_ + segment.deltaC_deg_e3;
    segmentTime_ms_ = segment.durationMs;
    segmentElapsed_ms_ = 0;
    alarmCode_ = 0;  // Clear error
    
    if (verboseLog_) {
        std::ostringstream oss;
        oss << "[SIM] Motion segment " << (int)segment.segmentId 
            << ": dZ=" << (segment.deltaZ_mm_e3 / 1000.0) << "mm"
            << " dC=" << (segment.deltaC_deg_e3 / 1000.0) << "deg"
            << " T=" << segment.durationMs << "ms";
        addDiagnosticLog(oss.str());
    }
    
    return true;
}

bool SimulationBackend::receiveStatus(protocol::MachineStatus& status) {
    // Build status packet from simulated state
    status.startMarker = 0xBB;
    status.endMarker = 0xCC;
    
    status.lastSegmentId = lastSegmentId_;
    status.xPosFeedback_mm_e3 = simZ_mm_e3_;
    status.cPosFeedback_deg_e3 = simC_deg_e3_;
    
    // Velocity: extrapolate from segment progress
    // velocity = delta / time (but in fixed-point: mm/s * 10 or deg/s * 10)
    if (segmentTime_ms_ > 0) {
        int32_t dZ = targetZ_mm_e3_ - simZ_mm_e3_;
        int32_t dC = targetC_deg_e3_ - simC_deg_e3_;
        status.xVelocity_mms_e1 = (int16_t)((dZ * 1000.0 / segmentTime_ms_) / 10.0);
        status.cVelocity_degs_e1 = (int16_t)((dC * 1000.0 / segmentTime_ms_) / 10.0);
    } else {
        status.xVelocity_mms_e1 = 0;
        status.cVelocity_degs_e1 = 0;
    }
    
    status.yStatus = 0;  // Bending: idle (no Y-axis in this simulation)
    status.bufferFreeSlots = 255;  // Simulation has infinite buffer
    status.alarmCode = alarmCode_;
    
    // Calculate CRC
    protocol::set_crc_machine_status(status);
    
    return true;
}

void SimulationBackend::poll(float dt) {
    // Update simulated motion
    interpolateMotion(dt);
}

void SimulationBackend::interpolateMotion(float dt) {
    // Advance segment time
    segmentElapsed_ms_ += (uint32_t)(dt * 1000.0f * simSpeed_);
    
    if (segmentTime_ms_ == 0) {
        return;  // No active segment
    }
    
    // Calculate progress (0.0 to 1.0)
    float progress = std::min(1.0f, (float)segmentElapsed_ms_ / (float)segmentTime_ms_);
    
    // Linear interpolation to target positions
    simZ_mm_e3_ = (int32_t)(simZ_mm_e3_ * (1.0f - progress) + targetZ_mm_e3_ * progress);
    simC_deg_e3_ = (int32_t)(simC_deg_e3_ * (1.0f - progress) + targetC_deg_e3_ * progress);
    
    // Segment complete
    if (progress >= 1.0f) {
        simZ_mm_e3_ = targetZ_mm_e3_;  // Snap to exact target
        simC_deg_e3_ = targetC_deg_e3_;
        segmentTime_ms_ = 0;  // Clear segment (no more motion)
        segmentElapsed_ms_ = 0;
    }
}

void SimulationBackend::emergencyStop() {
    // Stop all motion immediately
    targetZ_mm_e3_ = simZ_mm_e3_;
    targetC_deg_e3_ = simC_deg_e3_;
    segmentTime_ms_ = 0;
    segmentElapsed_ms_ = 0;
    alarmCode_ = 3;  // WATCHDOG (simulating emergency stop as watchdog event)
    
    addDiagnosticLog("[SIM] Emergency stop triggered");
}

void SimulationBackend::clearError() {
    alarmCode_ = 0;
    addDiagnosticLog("[SIM] Error cleared");
}

std::string SimulationBackend::getLastError() const {
    switch (alarmCode_) {
        case 0: return "OK";
        case 1: return "FOLLOWING_ERROR";
        case 2: return "ENCODER_FAULT";
        case 3: return "WATCHDOG";
        case 4: return "BUFFER_UNDERFLOW";
        case 5: return "CRC_ERROR";
        default: return "UNKNOWN";
    }
}

std::vector<std::string> SimulationBackend::getDiagnosticLog() const {
    return diagnosticLog_;
}

void SimulationBackend::clearDiagnosticLog() {
    diagnosticLog_.clear();
}

void SimulationBackend::setVerboseLogging(bool enabled) {
    verboseLog_ = enabled;
}

void SimulationBackend::addDiagnosticLog(const std::string& msg) {
    // Add timestamp
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    
    std::ostringstream oss;
    oss << "[" << std::put_time(std::localtime(&time), "%H:%M:%S") << "] " << msg;
    
    diagnosticLog_.push_back(oss.str());
    
    // Keep log size bounded (max 1000 entries)
    if (diagnosticLog_.size() > 1000) {
        diagnosticLog_.erase(diagnosticLog_.begin());
    }
}

// ═════════════════════════════════════════════════════════════════════
// HardwareBackend — Real Hardware Mode (USB Serial to Teensy)
// ═════════════════════════════════════════════════════════════════════

HardwareBackend::HardwareBackend() {
    // Initialize state
    portName_.clear();
    serialHandle_ = nullptr;
    connected_ = false;
    expectedSegmentId_ = 0;
    watchdogTimer_ms_ = 0;
    packetsSent_ = 0;
    packetsReceived_ = 0;
    crcErrors_ = 0;
}

HardwareBackend::~HardwareBackend() {
    shutdown();
}

bool HardwareBackend::initialize(const std::string& config) {
    // config contains port name (e.g., "COM5")
    if (config.empty()) {
        lastError_ = "Port name required for hardware backend";
        return false;
    }
    
    if (!openSerialPort(config, 115200)) {
        return false;
    }
    
    // Initialize Teensy interface
    teensyInterface_ = std::make_unique<TeensyInterface>();
    if (!teensyInterface_->connect(config)) {
        lastError_ = "Cannot connect to Teensy on " + config;
        closeSerialPort();
        return false;
    }
    
    portName_ = config;
    connected_ = true;
    
    // Send initial status query
    teensyInterface_->sendCommand("?\n");
    
    addDiagnosticLog("[HW] Connected to " + config);
    if (verboseLog_) {
        Logger::log("[HardwareBackend] Connected to " + config);
    }
    
    return true;
}

void HardwareBackend::shutdown() {
    closeSerialPort();
    connected_ = false;
    addDiagnosticLog("[HW] Disconnected");
}

bool HardwareBackend::isReady() const {
    return connected_;
}

std::string HardwareBackend::getStatusString() const {
    if (!connected_) {
        return "Hardware: DISCONNECTED";
    }
    std::ostringstream oss;
    oss << "Hardware (" << portName_ << "): " << packetsReceived_ 
        << " recv, " << packetsSent_ << " sent, " << crcErrors_ << " CRC err";
    return oss.str();
}

bool HardwareBackend::sendMotionSegment(const protocol::MotionSegment& segment) {
    if (!connected_) {
        lastError_ = "Hardware not connected";
        return false;
    }
    
    if (!teensyInterface_) {
        lastError_ = "Teensy interface not initialized";
        return false;
    }
    
    // Validate segment
    if (!segment.isValid()) {
        lastError_ = "Invalid segment marker";
        return false;
    }
    
    // Verify CRC
    if (!protocol::verify_motion_segment(segment)) {
        lastError_ = "CRC error on motion segment";
        return false;
    }
    
    // Convert MotionSegment to JSON commands
    double targetZ_mm = segment.deltaZ_mm_e3 * 0.001;    // From fixed-point (mm*1000 → mm)
    double targetC_deg = segment.deltaC_deg_e3 * 0.001;  // From fixed-point (deg*1000 → deg)
    
    // Send Z motion command
    std::string cmd_z = cmdMotionZ(targetZ_mm, 50.0);  // 50 mm/s default speed
    if (!teensyInterface_->sendCommand(cmd_z)) {
        lastError_ = "Failed to send Z motion command";
        return false;
    }
    
    // Send C motion command
    std::string cmd_c = cmdMotionC(targetC_deg, 20.0); // 20 deg/s default speed
    if (!teensyInterface_->sendCommand(cmd_c)) {
        lastError_ = "Failed to send C motion command";
        return false;
    }
    
    packetsSent_++;
    expectedSegmentId_ = (segment.segmentId + 1) & 0xFF;
    
    if (verboseLog_) {
        std::ostringstream oss;
        oss << "[HW] Z:" << targetZ_mm << "mm C:" << targetC_deg << "deg";
        addDiagnosticLog(oss.str());
    }
    
    return true;
}

bool HardwareBackend::receiveStatus(protocol::MachineStatus& status) {
    if (!connected_) {
        lastError_ = "Hardware not connected";
        return false;
    }
    
    if (!teensyInterface_) {
        lastError_ = "Teensy interface not initialized";
        return false;
    }
    
    // Try to receive status from Teensy
    TeensyStatus ts;
    if (!teensyInterface_->receiveStatus(ts)) {
        return false;  // No new data available
    }
    
    // Convert TeensyStatus to MachineStatus
    // Use only existing fields to maintain binary protocol compatibility
    
    // Z axis (feed)
    status.xPosFeedback_mm_e3 = (int32_t)(ts.z_feedback_mm * 1000.0);
    status.xVelocity_mms_e1 = (int16_t)(0);  // Not available from Teensy
    
    // C axis (rotation)
    status.cPosFeedback_deg_e3 = (int32_t)(ts.c_feedback_deg * 1000.0);
    status.cVelocity_degs_e1 = (int16_t)(0);  // Not available from Teensy
    
    // Bending/Y axis
    status.yStatus = ts.bend_current_deg;
    
    // Status and error
    status.alarmCode = 0;  // Teensy doesn't send alarm if all OK
    status.lastSegmentId = 0;  // Teensy doesn't send segment ID, use 0
    status.bufferFreeSlots = 255;  // Always available in our protocol
    
    packetsReceived_++;
    watchdogTimer_ms_ = 0;  // Reset watchdog on successful receive
    
    if (verboseLog_) {
        std::ostringstream oss;
        oss << "[HW] Z:" << ts.z_feedback_mm << "mm C:" << ts.c_feedback_deg << "deg";
        addDiagnosticLog(oss.str());
    }
    
    return true;
}

void HardwareBackend::poll(float dt) {
    if (!connected_) {
        return;
    }
    
    if (!teensyInterface_) {
        return;
    }
    
    // Process command queue
    teensyInterface_->processQueue();
    
    // Try to receive status every 100ms
    static float pollTimer = 0;
    pollTimer += dt;
    if (pollTimer >= 0.1f) {  // 100ms
        pollTimer = 0;
        teensyInterface_->sendCommand("?\n");  // Query status
    }
    
    // Update watchdog timer
    watchdogTimer_ms_ += (uint32_t)(dt * 1000.0f);
    
    // Check for watchdog timeout (1 second with no status updates = error)
    if (watchdogTimer_ms_ > 1000) {
        connected_ = false;
        lastError_ = "Watchdog timeout - no status updates from Teensy";
        addDiagnosticLog(lastError_);
    }
}

void HardwareBackend::emergencyStop() {
    if (!connected_) {
        return;
    }
    
    if (!teensyInterface_) {
        return;
    }
    
    addDiagnosticLog("[HW] Emergency stop triggered");
    teensyInterface_->sendCommand("ESTOP\n");  // Emergency stop command to Teensy
}

void HardwareBackend::clearError() {
    addDiagnosticLog("[HW] Error cleared");
    if (teensyInterface_) {
        teensyInterface_->sendCommand("STOP\n");  // Stop command to Teensy
    }
}

std::string HardwareBackend::getLastError() const {
    return lastError_;
}

std::vector<std::string> HardwareBackend::getDiagnosticLog() const {
    return diagnosticLog_;
}

void HardwareBackend::clearDiagnosticLog() {
    diagnosticLog_.clear();
}

void HardwareBackend::setVerboseLogging(bool enabled) {
    verboseLog_ = enabled;
}

// ─── Internal Serial I/O Methods ────────────────────────────────────

bool HardwareBackend::openSerialPort(const std::string& port, int baudRate) {
    #ifdef _WIN32
    // Windows implementation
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
        lastError_ = "Failed to open serial port: " + port;
        return false;
    }
    
    // Configure serial port settings
    DCB dcb = {0};
    dcb.DCBlength = sizeof(dcb);
    
    if (!GetCommState(hComm, &dcb)) {
        CloseHandle(hComm);
        lastError_ = "Failed to get COM state";
        return false;
    }
    
    dcb.BaudRate = baudRate;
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
        lastError_ = "Failed to set COM state";
        return false;
    }
    
    // Set timeouts
    COMMTIMEOUTS timeouts = {0};
    timeouts.ReadIntervalTimeout = 10;
    timeouts.ReadTotalTimeoutConstant = 100;
    timeouts.ReadTotalTimeoutMultiplier = 0;
    timeouts.WriteTotalTimeoutConstant = 100;
    timeouts.WriteTotalTimeoutMultiplier = 0;
    
    if (!SetCommTimeouts(hComm, &timeouts)) {
        CloseHandle(hComm);
        lastError_ = "Failed to set COM timeouts";
        return false;
    }
    
    serialHandle_ = hComm;
    return true;
    
    #else
    // Non-Windows: will be implemented later
    lastError_ = "Serial port not implemented for this platform";
    return false;
    #endif
}

void HardwareBackend::closeSerialPort() {
    if (serialHandle_ != nullptr) {
        #ifdef _WIN32
        CloseHandle((HANDLE)serialHandle_);
        #endif
        serialHandle_ = nullptr;
    }
}

bool HardwareBackend::writeBytes(const uint8_t* data, size_t len) {
    if (serialHandle_ == nullptr) {
        return false;
    }
    
    #ifdef _WIN32
    DWORD bytesWritten = 0;
    if (!WriteFile((HANDLE)serialHandle_, data, (DWORD)len, &bytesWritten, NULL)) {
        lastError_ = "Write failed";
        return false;
    }
    return (bytesWritten == len);
    #else
    return false;
    #endif
}

size_t HardwareBackend::readBytes(uint8_t* buffer, size_t maxLen) {
    if (serialHandle_ == nullptr) {
        return 0;
    }
    
    #ifdef _WIN32
    DWORD bytesRead = 0;
    if (!ReadFile((HANDLE)serialHandle_, buffer, (DWORD)maxLen, &bytesRead, NULL)) {
        return 0;
    }
    return bytesRead;
    #else
    return 0;
    #endif
}

bool HardwareBackend::processIncomingData() {
    // Read available bytes from serial port
    uint8_t tempBuffer[256];
    size_t bytesRead = readBytes(tempBuffer, sizeof(tempBuffer));
    
    if (bytesRead == 0) {
        return false;
    }
    
    // Append to receive buffer
    rxBuffer_.insert(rxBuffer_.end(), tempBuffer, tempBuffer + bytesRead);
    
    // Try to extract complete packets from buffer
    // Look for 0xBB (MachineStatus start)
    // This is placeholder; full implementation will parse packets correctly
    
    return true;
}

void HardwareBackend::addDiagnosticLog(const std::string& msg) {
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    
    std::ostringstream oss;
    oss << "[" << std::put_time(std::localtime(&time), "%H:%M:%S") << "] " << msg;
    
    diagnosticLog_.push_back(oss.str());
    
    if (diagnosticLog_.size() > 1000) {
        diagnosticLog_.erase(diagnosticLog_.begin());
    }
}

// ═════════════════════════════════════════════════════════════════════
// Backend Factory Functions
// ═════════════════════════════════════════════════════════════════════

namespace backend {

std::unique_ptr<Backend> createSimulation() {
    auto sim = std::make_unique<SimulationBackend>();
    sim->initialize();
    return sim;
}

std::unique_ptr<Backend> createHardware(const std::string& portName) {
    auto hw = std::make_unique<HardwareBackend>();
    if (!hw->initialize(portName)) {
        return nullptr;
    }
    return hw;
}

std::unique_ptr<Backend> createAuto(bool preferHardware, const std::string& portHint) {
    if (preferHardware && !portHint.empty()) {
        auto hw = createHardware(portHint);
        if (hw) {
            Logger::log("[Backend] Auto-created Hardware backend on " + portHint);
            return hw;
        }
        Logger::log("[Backend] Hardware connection failed, falling back to Simulation");
    }
    
    Logger::log("[Backend] Auto-created Simulation backend");
    return createSimulation();
}

}  // namespace backend
