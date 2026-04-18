// ─────────────────────────────────────────────────────────────────────
// protocol.h — Binary protocol structures for EXE ↔ Teensy communication
// ─────────────────────────────────────────────────────────────────────

#ifndef PROTOCOL_H
#define PROTOCOL_H
#include <cstdint>
#include <cstring>
#include <cstddef>

namespace protocol {
    constexpr int MOTION_SEGMENT_SIZE = 29;
    constexpr int MACHINE_STATUS_SIZE = 26;
    constexpr int MAX_BUFFER_SIZE = 2048;

    constexpr uint8_t PACKET_START_MOTION = 0xAA;
    constexpr uint8_t PACKET_START_STATUS = 0xBB;
    constexpr uint8_t PACKET_END = 0xCC;
    
    // Forward declarations for function signatures
    struct MotionSegment;
    struct MachineStatus;
    
    uint16_t crc16_ccitt(const uint8_t* data, size_t len);
    bool verify_motion_segment(const MotionSegment& seg);
    bool verify_machine_status(const MachineStatus& status);
    void set_crc_motion_segment(MotionSegment& seg);
    void set_crc_machine_status(MachineStatus& status);
    
    void encode_motion_segment(const MotionSegment& seg, uint8_t* buffer, size_t bufferSize);
    bool decode_motion_segment(const uint8_t* buffer, size_t bufferSize, MotionSegment& seg);
    void encode_machine_status(const MachineStatus& status, uint8_t* buffer, size_t bufferSize);
    bool decode_machine_status(const uint8_t* buffer, size_t bufferSize, MachineStatus& status);
    
    #pragma pack(push, 1)
    
    struct MotionSegment {
        uint8_t startMarker;
        uint8_t segmentId;
        int32_t deltaZ_mm_e3;
        int32_t deltaC_deg_e3;
        uint16_t vfdFreq_Hz_e1;
        uint16_t ioMask;
        uint32_t durationMs;
        uint16_t crc16;
        uint8_t reserved[8];
        uint8_t endMarker;
        
        bool isValid() const {
            return startMarker == 0xAA && endMarker == 0xCC;
        }
    };

    struct MachineStatus {
        uint8_t startMarker;
        uint8_t lastSegmentId;
        int32_t xPosFeedback_mm_e3;
        int32_t cPosFeedback_deg_e3;
        int16_t xVelocity_mms_e1;
        int16_t cVelocity_degs_e1;
        uint8_t yStatus;
        uint8_t bufferFreeSlots;
        uint8_t alarmCode;
        uint16_t crc16;
        uint8_t reserved[6];
        uint8_t endMarker;
        
        bool isValid() const {
            return startMarker == 0xBB && endMarker == 0xCC;
        }
    };

    #pragma pack(pop)

    // ─── Inline Implementations ─────────────────────────────────────
    
    inline bool verify_motion_segment(const MotionSegment& seg) {
        // Check markers
        if (seg.startMarker != PACKET_START_MOTION || seg.endMarker != PACKET_END) {
            return false;
        }
        // CRC check would go here
        return true;
    }
    
    inline bool verify_machine_status(const MachineStatus& status) {
        // Check markers
        if (status.startMarker != PACKET_START_STATUS || status.endMarker != PACKET_END) {
            return false;
        }
        // CRC check would go here
        return true;
    }
    
    inline void set_crc_motion_segment(MotionSegment& seg) {
        seg.crc16 = 0;  // Clear before calculation
        size_t crc_offset = offsetof(MotionSegment, crc16);
        seg.crc16 = crc16_ccitt((const uint8_t*)&seg, crc_offset);
    }
    
    inline void set_crc_machine_status(MachineStatus& status) {
        status.crc16 = 0;  // Clear before calculation
        size_t crc_offset = offsetof(MachineStatus, crc16);
        status.crc16 = crc16_ccitt((const uint8_t*)&status, crc_offset);
    }
    
    inline uint16_t crc16_ccitt(const uint8_t* data, size_t len) {
        uint16_t crc = 0xFFFF;  // CCITT initial value
        for (size_t i = 0; i < len; i++) {
            crc ^= ((uint16_t)data[i]) << 8;
            for (int j = 0; j < 8; j++) {
                if (crc & 0x8000) {
                    crc = (crc << 1) ^ 0x1021;  // CCITT polynomial
                } else {
                    crc = crc << 1;
                }
                crc &= 0xFFFF;
            }
        }
        return crc;
    }
    
    inline void encode_motion_segment(const MotionSegment& seg, uint8_t* buffer, size_t bufferSize) {
        if (bufferSize < sizeof(MotionSegment)) return;
        std::memcpy(buffer, &seg, sizeof(MotionSegment));
    }
    
    inline bool decode_motion_segment(const uint8_t* buffer, size_t bufferSize, MotionSegment& seg) {
        if (bufferSize < sizeof(MotionSegment)) return false;
        std::memcpy(&seg, buffer, sizeof(MotionSegment));
        return verify_motion_segment(seg);
    }
    
    inline void encode_machine_status(const MachineStatus& status, uint8_t* buffer, size_t bufferSize) {
        if (bufferSize < sizeof(MachineStatus)) return;
        std::memcpy(buffer, &status, sizeof(MachineStatus));
    }
    
    inline bool decode_machine_status(const uint8_t* buffer, size_t bufferSize, MachineStatus& status) {
        if (bufferSize < sizeof(MachineStatus)) return false;
        std::memcpy(&status, buffer, sizeof(MachineStatus));
        return verify_machine_status(status);
    }
}

#endif // PROTOCOL_H
