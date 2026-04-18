/*
 * serial_interface.h — Teensy JSON Serial Communication
 * v2.7: Handles JSON-formatted commands and status responses
 */

#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <queue>
#include <cstdint>
#include <nlohmann/json.hpp>

// Forward declare to avoid circular includes
namespace protocol {
    struct MotionSegment;
    struct MachineStatus;
}

namespace serial_interface {

// ═════════════════════════════════════════════════════════════════════
// TEENSY v4.21 COMMAND FORMATS (JSON)
// ═════════════════════════════════════════════════════════════════════

// Motion Commands
// ─────────────────────────────────────────────────────────────────────
inline std::string cmdMotionZ(double mm, double speed_mms) {
    return std::string("MZ ") + std::to_string((int)mm) + "," + std::to_string((int)speed_mms) + "\n";
}

inline std::string cmdMotionC(double deg, double speed_degs) {
    return std::string("MC ") + std::to_string((int)deg) + "," + std::to_string((int)speed_degs) + "\n";
}

// Bending Commands
// ─────────────────────────────────────────────────────────────────────
inline std::string cmdBendTarget(int angle_deg) {
    return std::string("TGT ") + std::to_string(angle_deg) + "\n";
}

inline std::string cmdBendStart() {
    return std::string("CMD 4\n");
}

inline std::string cmdBendZero() {
    return std::string("BZ\n");
}

// Servo Control
// ─────────────────────────────────────────────────────────────────────
inline std::string cmdServoEnable(bool enable) {
    return std::string("SON ") + (enable ? "1\n" : "0\n");
}

// Pneumatic Control (ACTIVE LOW!)
// ─────────────────────────────────────────────────────────────────────
inline std::string cmdClamp() {
    return std::string("CLAMP\n");  // PIN35 = LOW (active)
}

inline std::string cmdUnclamp() {
    return std::string("UNCLAMP\n");  // PIN36 = LOW (active)
}

inline std::string cmdRelayOff() {
    return std::string("RELAYOFF\n");  // Both HIGH (inactive)
}

// VFD Control
// ─────────────────────────────────────────────────────────────────────
inline std::string cmdVfdFrequency(double hz, int direction) {
    // direction: 1=forward (FWD), 0=reverse (REV)
    return std::string("VFDFREQ ") + std::to_string((int)hz) + "," + std::to_string(direction) + "\n";
}

inline std::string cmdVfdStop() {
    return std::string("VFDSTOP\n");
}

// System Commands
// ─────────────────────────────────────────────────────────────────────
inline std::string cmdStatusQuery() {
    return std::string("?\n");  // Request JSON status
}

inline std::string cmdStop() {
    return std::string("STOP\n");
}

inline std::string cmdEmergencyStop() {
    return std::string("ESTOP\n");
}

inline std::string cmdCalibration(double z_mm, double c_deg, int bend_ticks) {
    return std::string("CAL ") + std::to_string((int)(z_mm * 10)) + "," 
           + std::to_string((int)(c_deg * 10)) + "," + std::to_string(bend_ticks) + "\n";
}

// ═════════════════════════════════════════════════════════════════════
// TEENSY v4.21 STATUS RESPONSE (JSON)
// ═════════════════════════════════════════════════════════════════════

struct TeensyStatus {
    // Version
    std::string firmware_version;  // "4.21"
    
    // Motion
    double z_mm = 0.0;
    double z_target_mm = 0.0;
    int z_state = 0;  // 0=idle, 1=accel, 2=moving
    
    double c_deg = 0.0;
    double c_target_deg = 0.0;
    int c_state = 0;
    
    // Encoder feedback
    long z_encoder_ticks = 0;
    long c_encoder_ticks = 0;
    double z_feedback_mm = 0.0;
    double c_feedback_deg = 0.0;
    
    // Bending
    int bend_current_deg = 0;
    int bend_target_deg = 0;
    int bend_cycle = 1;  // 1=forward, 2=backward
    bool bend_done = false;
    bool clamp_closed = false;
    
    // VFD
    double vfd_frequency_hz = 0.0;
    double vfd_frequency_target_hz = 0.0;
    double vfd_current_a = 0.0;
    uint16_t vfd_control_word = 0;
    bool vfd_simulation_mode = false;
    
    // Servo
    bool servo_z_enabled = false;
    bool servo_c_enabled = false;
    
    // Inputs
    bool pedal_forward = false;
    bool pedal_reverse = false;
    bool mode_auto = false;
    bool limit_z_min = false;
    bool limit_z_max = false;
    
    // Modbus
    uint32_t mb_rx = 0;
    uint32_t mb_tx = 0;
    uint32_t mb_errors = 0;
    
    // Diagnostics
    uint32_t loop_hz = 0;
    uint32_t step_isr_hz = 0;
    bool is_connected = true;
};

// ═════════════════════════════════════════════════════════════════════
// JSON PARSING
// ═════════════════════════════════════════════════════════════════════

inline bool parseTeensyStatus(const std::string& json_str, TeensyStatus& status) {
    try {
        auto json = nlohmann::json::parse(json_str);
        
        // Version
        if (json.contains("v")) status.firmware_version = json["v"].get<std::string>();
        
        // Z motion
        if (json.contains("z")) {
            auto& z = json["z"];
            if (z.contains("mm")) status.z_mm = z["mm"].get<double>();
            if (z.contains("st")) status.z_state = z["st"].get<int>();
            if (z.contains("son")) status.servo_z_enabled = z["son"].get<int>() != 0;
        }
        
        // C motion
        if (json.contains("c")) {
            auto& c = json["c"];
            if (c.contains("deg")) status.c_deg = c["deg"].get<double>();
            if (c.contains("st")) status.c_state = c["st"].get<int>();
            if (c.contains("son")) status.servo_c_enabled = c["son"].get<int>() != 0;
        }
        
        // Encoder feedback
        if (json.contains("enc")) {
            auto& enc = json["enc"];
            if (enc.contains("zCnt")) status.z_encoder_ticks = enc["zCnt"].get<long>();
            if (enc.contains("cCnt")) status.c_encoder_ticks = enc["cCnt"].get<long>();
            if (enc.contains("zMm")) status.z_feedback_mm = enc["zMm"].get<double>();
            if (enc.contains("cDeg")) status.c_feedback_deg = enc["cDeg"].get<double>();
        }
        
        // Bending
        if (json.contains("bend")) {
            auto& bend = json["bend"];
            if (bend.contains("cur")) status.bend_current_deg = bend["cur"].get<int>();
            if (bend.contains("tgt")) status.bend_target_deg = bend["tgt"].get<int>();
            if (bend.contains("cyc")) status.bend_cycle = bend["cyc"].get<int>();
            if (bend.contains("done")) status.bend_done = bend["done"].get<int>() != 0;
            if (bend.contains("clampClosed")) status.clamp_closed = bend["clampClosed"].get<int>() != 0;
        }
        
        // VFD
        if (json.contains("vfd")) {
            auto& vfd = json["vfd"];
            if (vfd.contains("freq")) status.vfd_frequency_hz = vfd["freq"].get<double>();
            if (vfd.contains("freqTgt")) status.vfd_frequency_target_hz = vfd["freqTgt"].get<double>();
            if (vfd.contains("cur")) status.vfd_current_a = vfd["cur"].get<double>();
            if (vfd.contains("sim")) status.vfd_simulation_mode = vfd["sim"].get<int>() != 0;
        }
        
        // Limits
        if (json.contains("lim")) {
            auto& lim = json["lim"];
            if (lim.contains("zMin")) status.limit_z_min = lim["zMin"].get<int>() != 0;
            if (lim.contains("zMax")) status.limit_z_max = lim["zMax"].get<int>() != 0;
        }
        
        // Modbus
        if (json.contains("mb")) {
            auto& mb = json["mb"];
            if (mb.contains("rx")) status.mb_rx = mb["rx"].get<uint32_t>();
            if (mb.contains("tx")) status.mb_tx = mb["tx"].get<uint32_t>();
            if (mb.contains("err")) status.mb_errors = mb["err"].get<uint32_t>();
        }
        
        // Diagnostics
        if (json.contains("diag")) {
            auto& diag = json["diag"];
            if (diag.contains("loopHz")) status.loop_hz = diag["loopHz"].get<uint32_t>();
            if (diag.contains("stepHz")) status.step_isr_hz = diag["stepHz"].get<uint32_t>();
        }
        
        return true;
    }
    catch (const std::exception& e) {
        // JSON parse error
        return false;
    }
}

// ═════════════════════════════════════════════════════════════════════
// COMMAND QUEUE FOR BATCHING
// ═════════════════════════════════════════════════════════════════════

class CommandQueue {
private:
    std::queue<std::string> commands_;

public:
    void enqueue(const std::string& cmd) {
        commands_.push(cmd);
    }
    
    std::string dequeue() {
        if (commands_.empty()) return "";
        std::string cmd = commands_.front();
        commands_.pop();
        return cmd;
    }
    
    bool empty() const {
        return commands_.empty();
    }
    
    size_t size() const {
        return commands_.size();
    }
    
    void clear() {
        while (!commands_.empty()) commands_.pop();
    }
};

// ═════════════════════════════════════════════════════════════════════
// INTEGRATION WITH BACKEND
// ═════════════════════════════════════════════════════════════════════

class TeensyInterface {
private:
    HANDLE serial_port_ = INVALID_HANDLE_VALUE;
    CommandQueue cmd_queue_;
    std::string rx_buffer_;
    TeensyStatus last_status_;
    bool connected_ = false;

public:
    TeensyInterface() = default;
    ~TeensyInterface() { close(); }
    
    // Connect to Teensy (port like "COM5")
    bool connect(const std::string& port) {
        serial_port_ = CreateFileA(
            port.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0, NULL,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            NULL
        );
        
        if (serial_port_ == INVALID_HANDLE_VALUE) {
            return false;
        }
        
        // Configure port: 115200 baud, 8 data, 1 stop
        DCB dcb = {0};
        dcb.DCBlength = sizeof(dcb);
        GetCommState(serial_port_, &dcb);
        dcb.BaudRate = CBR_115200;
        dcb.ByteSize = 8;
        dcb.StopBits = ONESTOPBIT;
        dcb.Parity = NOPARITY;
        SetCommState(serial_port_, &dcb);
        
        connected_ = true;
        return true;
    }
    
    void close() {
        if (serial_port_ != INVALID_HANDLE_VALUE) {
            CloseHandle(serial_port_);
            serial_port_ = INVALID_HANDLE_VALUE;
            connected_ = false;
        }
    }
    
    bool isConnected() const { return connected_; }
    
    // Send command
    bool sendCommand(const std::string& cmd) {
        if (!connected_) return false;
        
        DWORD bytes_written = 0;
        BOOL result = WriteFile(
            serial_port_,
            cmd.c_str(),
            (DWORD)cmd.size(),
            &bytes_written,
            NULL
        );
        
        return result && bytes_written == cmd.size();
    }
    
    // Receive status JSON
    bool receiveStatus(TeensyStatus& status) {
        if (!connected_) return false;
        
        // Read available data
        DWORD bytes_available = 0;
        DWORD errors = 0;
        if (!ClearCommError(serial_port_, &errors, NULL)) {
            return false;
        }
        
        if (bytes_available > 0) {
            DWORD bytes_read = 0;
            char buffer[4096];
            ReadFile(serial_port_, buffer, sizeof(buffer) - 1, &bytes_read, NULL);
            
            if (bytes_read > 0) {
                buffer[bytes_read] = '\0';
                rx_buffer_ += buffer;
            }
        }
        
        // Extract JSON messages (delimited by \n)
        size_t pos = 0;
        while ((pos = rx_buffer_.find('\n')) != std::string::npos) {
            std::string json_line = rx_buffer_.substr(0, pos);
            rx_buffer_ = rx_buffer_.substr(pos + 1);
            
            // Try to parse
            if (parseTeensyStatus(json_line, status)) {
                last_status_ = status;
                return true;
            }
        }
        
        return false;
    }
    
    // Get last valid status
    const TeensyStatus& getLastStatus() const {
        return last_status_;
    }
    
    // Enqueue command
    void queueCommand(const std::string& cmd) {
        cmd_queue_.enqueue(cmd);
    }
    
    // Send queued commands
    void processQueue() {
        while (!cmd_queue_.empty()) {
            std::string cmd = cmd_queue_.dequeue();
            sendCommand(cmd);
        }
    }
};

}  // namespace serial_interface

// ═════════════════════════════════════════════════════════════════════
// COMPATIBILITY LAYER: MotionSegment ↔ Teensy Commands
// ═════════════════════════════════════════════════════════════════════

inline std::string convertMotionSegmentToTeensyJSON(const protocol::MotionSegment& seg) {
    // Z motion
    std::string z_cmd = serial_interface::cmdMotionZ(
        seg.deltaZ_mm_e3 * 0.001,  // Convert from fixed-point (mm*1000 → mm)
        50.0  // Default speed: 50 mm/s (will be configurable)
    );
    
    // C motion
    std::string c_cmd = serial_interface::cmdMotionC(
        seg.deltaC_deg_e3 * 0.001,  // Convert from fixed-point (deg*1000 → deg)
        20.0  // Default speed: 20 deg/s
    );
    
    return z_cmd + c_cmd;
}
