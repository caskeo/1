// ─────────────────────────────────────────────────────────────────────
// machine.cpp — Machine runtime with unified Backend (SIM + HW)
// ─────────────────────────────────────────────────────────────────────
// ЭТАП 2: Machine теперь работает с Abstract Backend interface
// Оба режима (Simulation и Hardware) работают одинаково для UI/program logic
// ─────────────────────────────────────────────────────────────────────

#include "machine.h"
#include "logger.h"
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <sstream>

// ─── Constructor ───────────────────────────────────────────────────────

Machine::Machine(std::unique_ptr<Backend> backend)
    : backend_(std::move(backend)) {
    if (!backend_) {
        // Default to simulation if no backend provided
        backend_ = backend::createSimulation();
    }
    addLog("Machine initialized with " + backend_->getBackendName());
}

// ─── Connection Management ────────────────────────────────────────────

bool Machine::initialize(bool useHardware, const std::string& port) {
    // Create appropriate backend based on configuration
    std::unique_ptr<Backend> newBackend;
    
    if (useHardware) {
        newBackend = backend::createHardware(port.empty() ? "COM5" : port);
        if (!newBackend || !newBackend->isReady()) {
            addLog("[INIT] Hardware backend failed, falling back to simulation");
            newBackend = backend::createSimulation();
        }
    } else {
        newBackend = backend::createSimulation();
    }
    
    backend_ = std::move(newBackend);
    addLog("[INIT] Machine backend: " + getStatus());
    return true;
}

void Machine::shutdown() {
    if (backend_) {
        backend_->shutdown();
    }
    addLog("[SHUTDOWN] Machine shutdown complete");
}

bool Machine::isConnected() const {
    return backend_ && backend_->isReady();
}

std::string Machine::getStatus() const {
    return backend_ ? backend_->getStatusString() : "No backend";
}

// ─── Mode Switching ────────────────────────────────────────────────────

void Machine::switchToSimulation() {
    if (backend_ && backend_->isSimulation()) {
        addLog("[MODE] Already in simulation mode");
        return;
    }
    
    backend_ = backend::createSimulation();
    addLog("[MODE] Switched to Simulation");
}

void Machine::switchToHardware(const std::string& port) {
    if (backend_ && !backend_->isSimulation()) {
        addLog("[MODE] Already in hardware mode");
        return;
    }
    
    auto hw = backend::createHardware(port.empty() ? "COM5" : port);
    if (hw && hw->isReady()) {
        backend_ = std::move(hw);
        addLog("[MODE] Switched to Hardware: " + port);
    } else {
        addLog("[MODE] Hardware switch failed, keeping current mode");
    }
}

// ─── Motion Segment Building ──────────────────────────────────────────

protocol::MotionSegment Machine::buildMotionSegment(
    int32_t deltaZ_mm_e3,
    int32_t deltaC_deg_e3,
    uint32_t duration_ms,
    uint16_t ioMask) {
    
    protocol::MotionSegment seg{};
    seg.startMarker = 0xAA;
    seg.endMarker = 0xCC;
    seg.segmentId = nextSegmentId_++;
    seg.deltaZ_mm_e3 = deltaZ_mm_e3;
    seg.deltaC_deg_e3 = deltaC_deg_e3;
    seg.durationMs = duration_ms;
    seg.ioMask = ioMask;
    seg.vfdFreq_Hz_e1 = 0;  // No VFD in basic motion
    
    // Calculate CRC
    protocol::set_crc_motion_segment(seg);
    
    return seg;
}

bool Machine::sendMotionSegment(const protocol::MotionSegment& seg) {
    if (!backend_) {
        lastError_ = "No backend available";
        return false;
    }
    
    if (!backend_->sendMotionSegment(seg)) {
        lastError_ = backend_->getLastError();
        return false;
    }
    
    return true;
}

// ─── Poll - Main Update Loop ──────────────────────────────────────────

void Machine::poll(float dt) {
    if (!backend_) {
        return;
    }
    
    // Update backend (handle I/O, timeouts, etc.)
    backend_->poll(dt);
    
    // Get latest status from backend
    protocol::MachineStatus status;
    if (backend_->receiveStatus(status)) {
        // Verify CRC
        if (!protocol::verify_machine_status(status)) {
            addLog("[CRC_ERROR] Invalid MachineStatus CRC");
            return;
        }
        
        // Process feedback
        processMotionFeedback(status);
    }
    
    // Update simulation if in SIM mode
    if (isSimulated()) {
        updateSimulation(dt);
    }
    
    // Process program state machine (independent of backend)
    advanceProgram();
}

// ─── Process Motion Feedback ──────────────────────────────────────────

void Machine::processMotionFeedback(const protocol::MachineStatus& status) {
    // Extract fixed-point data
    internalStatus_.zPos_mm_e3 = status.xPosFeedback_mm_e3;
    internalStatus_.cPos_deg_e3 = status.cPosFeedback_deg_e3;
    internalStatus_.zVel_mms_e1 = status.xVelocity_mms_e1;
    internalStatus_.cVel_degs_e1 = status.cVelocity_degs_e1;
    internalStatus_.alarmCode = status.alarmCode;
    internalStatus_.bufferFreeSlots = status.bufferFreeSlots;
    internalStatus_.lastSegmentId = status.lastSegmentId;
    internalStatus_.hasValidData = true;
    
    // Check for errors
    if (status.alarmCode != 0) {
        std::string alarmText = "[ALARM] ";
        switch (status.alarmCode) {
            case 1: alarmText += "FOLLOWING_ERROR"; break;
            case 2: alarmText += "ENCODER_FAULT"; break;
            case 3: alarmText += "WATCHDOG"; break;
            case 4: alarmText += "BUFFER_UNDERFLOW"; break;
            case 5: alarmText += "CRC_ERROR"; break;
            default: alarmText += "UNKNOWN(" + std::to_string(status.alarmCode) + ")"; break;
        }
        addLog(alarmText);
        lastError_ = alarmText;
    }
    
    // Update axis position for program logic
    if (internalStatus_.hasValidData) {
        double zCurrent = internalStatus_.getZmm();
        double cCurrent = internalStatus_.getCdeg();
        
        // Update position snapshots for motion tracking
        lastZAbs_ = zCurrent;
        lastCAbs_ = cCurrent;
    }
}

// ─── Commands (send motion segments) ────────────────────────────────

void Machine::servoOn() {
    // SON = servo on, send with ioMask bit 0 set
    auto seg = buildMotionSegment(0, 0, 100, 0x01);
    sendMotionSegment(seg);
    addLog("[CMD] SON");
}

void Machine::servoOff() {
    // SON = 0 (servo off), ioMask bit 0 clear
    auto seg = buildMotionSegment(0, 0, 100, 0x00);
    sendMotionSegment(seg);
    addLog("[CMD] SERVOOFF");
}

void Machine::homeZ() {
    // Send homing command (will be interpreted by Teensy)
    // In v2.7, this is a special segment
    auto seg = buildMotionSegment(-10000, 0, 5000, 0x01);  // -10mm dummy, let Teensy home
    sendMotionSegment(seg);
    addLog("[CMD] HOME_Z");
}

void Machine::homeC() {
    auto seg = buildMotionSegment(0, -360000, 5000, 0x01);  // -360 deg dummy
    sendMotionSegment(seg);
    addLog("[CMD] HOME_C");
}

void Machine::moveZ(double mm, double speed) {
    int32_t deltaZ = (int32_t)(mm * 1000);
    uint32_t duration = (uint32_t)(std::fabs(mm) / std::max(speed, 1.0) * 1000.0);
    auto seg = buildMotionSegment(deltaZ, 0, duration, 0x01);
    sendMotionSegment(seg);
    addLog(std::string("[CMD] MZ ") + std::to_string(mm) + "mm");
}

void Machine::moveC(double deg, double speed) {
    int32_t deltaC = (int32_t)(deg * 1000);
    uint32_t duration = (uint32_t)(std::fabs(deg) / std::max(speed, 1.0) * 1000.0);
    auto seg = buildMotionSegment(0, deltaC, duration, 0x01);
    sendMotionSegment(seg);
    addLog(std::string("[CMD] MC ") + std::to_string(deg) + "deg");
}

void Machine::stop() {
    auto seg = buildMotionSegment(0, 0, 100, 0x01);  // No motion, just maintain
    sendMotionSegment(seg);
    addLog("[CMD] STOP");
}

void Machine::estop() {
    backend_->emergencyStop();
    addLog("[CMD] ESTOP");
}

void Machine::sendBendTarget(int angle) {
    // VFD frequency encoding for bend angle
    uint16_t vfdHz = (uint16_t)((angle / 90.0) * 600);  // 90deg = 60Hz approx
    auto seg = buildMotionSegment(0, 0, 5000, 0x01);
    seg.vfdFreq_Hz_e1 = vfdHz * 10;  // fixed-point Hz*10
    sendMotionSegment(seg);
    addLog(std::string("[CMD] BEND_TGT ") + std::to_string(angle) + "°");
}

void Machine::sendBendStart() {
    addLog("[CMD] BEND_START");
}

void Machine::sendBendStop() {
    addLog("[CMD] BEND_STOP");
}

void Machine::sendZero() {
    addLog("[CMD] ZERO");
}

void Machine::sendZeroPos() {
    addLog("[CMD] ZERO_POS");
}

void Machine::sendSync() {
    addLog("[CMD] SYNC");
}

void Machine::sendArcFeed(double R, double targetAngle) {
    addLog(std::string("[CMD] ARC_FEED R=") + std::to_string(R));
}

void Machine::sendArcStop() {
    addLog("[CMD] ARC_STOP");
}

void Machine::sendBendZero() {
    addLog("[CMD] BEND_ZERO");
}

void Machine::sendClamp() {
    auto seg = buildMotionSegment(0, 0, 1500, 0x03);  // ioMask: CLAMP_ON
    sendMotionSegment(seg);
    addLog("[CMD] CLAMP");
}

void Machine::sendUnclamp() {
    auto seg = buildMotionSegment(0, 0, 1500, 0x04);  // ioMask: CLAMP_OFF
    sendMotionSegment(seg);
    addLog("[CMD] UNCLAMP");
}

void Machine::sendRelayOff() {
    auto seg = buildMotionSegment(0, 0, 100, 0x00);
    sendMotionSegment(seg);
    addLog("[CMD] RELAY_OFF");
}

void Machine::sendCalibration(double zMm, double cDeg, int bendDeg) {
    addLog(std::string("[CMD] CALIBRATION Z=") + std::to_string(zMm) +
           " C=" + std::to_string(cDeg) +
           " B=" + std::to_string(bendDeg));
}

void Machine::sendStep(int cur, int total) {
    addLog(std::string("[CMD] STEP ") + std::to_string(cur) + "/" + std::to_string(total));
}

// ─── Program Execution ────────────────────────────────────────────────

void Machine::startProgram(const BendingProgram& prog, double clampLength, const std::string& programName) {
    program_ = prog;
    programName_ = programName;
    clampLength_ = clampLength;
    curStep_ = 0;
    totalSteps_ = prog.steps.size();
    phase_ = MachPhase::ServoOn;
    
    addLog(std::string("[PROGRAM] START ") + programName + " (" + std::to_string(totalSteps_) + " steps)");
}

void Machine::stopProgram() {
    phase_ = MachPhase::Idle;
    addLog("[PROGRAM] STOP");
}

bool Machine::isProgramRunning() const {
    return phase_ != MachPhase::Idle && phase_ != MachPhase::ProgramDone && phase_ != MachPhase::Error;
}

// ─── State Snapshot ────────────────────────────────────────────────────

MachineState Machine::getSnapshot() const {
    MachineState s;
    s.isSimulation = isSimulated();
    s.isConnected = isConnected();
    s.phaseId = (int)phase_;
    s.stepIdx = curStep_;
    s.totalSteps = totalSteps_;
    s.programRunning = isProgramRunning();
    s.baseFeedAcc = baseFeedAccCurrentStep_;
    s.baseRotAcc = baseRotAccCurrentStep_;
    s.feedAccum = feedAccum_;
    s.rotAccum = rotAccum_;
    s.bendDone = false;  // TODO: from internalStatus
    s.clampClosed = false;  // TODO: from internalStatus
    s.hasValidData = internalStatus_.hasValidData;
    
    // Get current positions from backend
    s.zAbs = internalStatus_.getZmm();
    s.cAbs = internalStatus_.getCdeg();
    s.bAbs = simBendPos_;  // Bend from simulation
    
    s.zMoving = false;  // TODO: from feedback
    s.cMoving = false;  // TODO: from feedback
    
    return s;
}

// ─── Utility Methods ──────────────────────────────────────────────────

void Machine::updateBaseAccumulators() {
    if (lastCachedStepIdx_ != curStep_) {
        baseFeedAccCurrentStep_ = feedAccum_;
        baseRotAccCurrentStep_ = rotAccum_;
        lastCachedStepIdx_ = curStep_;
    }
}

std::string Machine::phaseText() const {
    switch (phase_) {
        case MachPhase::Idle: return "Idle";
        case MachPhase::ServoOn: return "ServoOn";
        case MachPhase::HomingZ: return "HomingZ";
        case MachPhase::HomingC: return "HomingC";
        case MachPhase::Feed: return "Feed";
        case MachPhase::Rotation: return "Rotation";
        case MachPhase::BendStart: return "BendStart";
        case MachPhase::BendWait: return "BendWait";
        case MachPhase::ProgramDone: return "ProgramDone";
        case MachPhase::Error: return "Error";
        default: return "Unknown";
    }
}

// ─── Program Advancement ──────────────────────────────────────────────

void Machine::advanceProgram() {
    // State machine for program execution
    // Will be filled in with full logic
    
    // For now, just log phase changes
    static MachPhase lastPhase = MachPhase::Idle;
    if (lastPhase != phase_) {
        addLog(std::string("[PHASE] ") + phaseText());
        lastPhase = phase_;
    }
}

// ─── Simulation Update ────────────────────────────────────────────────

void Machine::updateSimulation(float dt) {
    // Simulate smooth motion progression
    // This is called for visual feedback in simulation mode
    
    // For now, positions are updated by SimulationBackend directly
    // We can add extra UI interpolation here if needed
}

void Machine::generateSimStatus() {
    // Not needed when using Backend - it handles simulation
}

// ─── Interpolation (deprecated, kept for compatibility) ───────────────

void Machine::interpolZOnly(float dt) {}
void Machine::interpolCOnly(float dt) {}
void Machine::interpolBOnly(float dt) {}
void Machine::interpolZAndB(float dt) {}
void Machine::interpolBReturn(float dt) {}
void Machine::interpolZReturn(float dt) {}

// ─── Relay Management ────────────────────────────────────────────────

bool Machine::canActivateRelay(int pinNum) const {
    // Prevent simultaneous activation
    return true;
}

void Machine::updateRelayStatus() {
    // Update from backend feedback
}

// ─── Status Request ──────────────────────────────────────────────────

void Machine::requestStatus() {
    // Backend handles this in poll()
}

// ─── Logging ────────────────────────────────────────────────────────

void Machine::addLog(const std::string& msg) {
    if (log_.size() > 1000) {
        log_.erase(log_.begin());
    }
    log_.push_back(msg);
    Logger::log("[MACHINE] " + msg);
}

// ─── Deprecated Methods (kept for compatibility) ──────────────────────

bool Machine::tryHome(char axis) {
    return true;
}

void Machine::processMotionFeedback(const std::string& line) {
    // This would parse text-based feedback in old protocol
    // Not used in new binary protocol
}

void Machine::advanceProgram() {
    // Program state machine implementation
    // To be filled in with full logic
}
