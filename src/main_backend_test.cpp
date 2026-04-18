// ─────────────────────────────────────────────────────────────────────
// main_backend_test.cpp — Backend integration test (without machine.cpp)
// v2.7: Test HardwareBackend ↔ Teensy JSON communication
// ─────────────────────────────────────────────────────────────────────

#include "common/backend.h"
#include "io/serial_interface.h"
#include <iostream>
#include <chrono>
#include <thread>

int main() {
    std::cout << "╔════════════════════════════════════════════╗\n";
    std::cout << "║ TubeBender v2.7 — Backend Integration Test║\n";
    std::cout << "║ Hardware: Teensy 4.1 (v4.21 firmware)     ║\n";
    std::cout << "╚════════════════════════════════════════════╝\n\n";

    // Try hardware backend first, fall back to simulation
    auto backend = backend::createHardware("COM5");
    
    if (!backend || !backend->initialize("COM5")) {
        std::cout << "⚠️  Hardware backend unavailable, using SIMULATION mode\n";
        backend = backend::createSimulation();
        if (!backend) {
            std::cerr << "❌ Failed to create simulation backend\n";
            return 1;
        }
    }

    // Initialize (only if hardware)
    std::cout << "🔌 Initializing backend...\n";
    if (backend->isSimulation()) {
        backend->initialize("");  // Simulation doesn't need port
        std::cout << "📊 Using SIMULATION backend (no hardware connected)\n";
    } else {
        if (!backend->initialize("COM5")) {
            std::cerr << "❌ Failed to initialize hardware: " << backend->getLastError() << "\n";
            return 1;
        }
    }

    std::cout << "✅ Backend initialized\n";
    std::cout << "📋 Status: " << backend->getStatusString() << "\n";
    std::cout << "🔍 Backend type: " << backend->getBackendName() << "\n";
    std::cout << "🏃 Simulation mode: " << (backend->isSimulation() ? "YES" : "NO") << "\n";

    // Test: Poll a few times to receive initial status
    std::cout << "\n📡 Polling for initial status...\n";
    for (int i = 0; i < 5; i++) {
        backend->poll(0.1f);
        protocol::MachineStatus status;
        if (backend->receiveStatus(status)) {
            std::cout << "✓ Status received\n";
            std::cout << "  Z pos: " << status.xPosFeedback_mm_e3 * 0.001 << " mm\n";
            std::cout << "  C pos: " << status.cPosFeedback_deg_e3 * 0.001 << " deg\n";
            std::cout << "  Alarm: " << (int)status.alarmCode << "\n";
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // Test: Send a small motion command
    std::cout << "\n🎯 Sending test motion command...\n";
    protocol::MotionSegment seg{};
    seg.startMarker = 0xAA;
    seg.segmentId = 1;
    seg.deltaZ_mm_e3 = 5000;      // 5 mm
    seg.deltaC_deg_e3 = 10000;    // 10 deg
    seg.vfdFreq_Hz_e1 = 500;      // 50 Hz (e1 = *10)
    seg.durationMs = 2000;        // 2 seconds
    seg.ioMask = 0;
    seg.endMarker = 0xCC;

    if (backend->sendMotionSegment(seg)) {
        std::cout << "✓ Motion command sent successfully\n";
    } else {
        std::cout << "❌ Failed to send motion command\n";
    }

    // Cleanup
    std::cout << "\n🛑 Shutting down...\n";
    backend->shutdown();
    std::cout << "✅ Backend shutdown complete\n";

    return 0;
}
