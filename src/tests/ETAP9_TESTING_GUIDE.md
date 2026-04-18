# ETAP 9: Unit Testing - Comprehensive Guide

## Overview

This document provides complete guidance for running, understanding, and maintaining unit tests across all TubeBender ETAPs (1-8). The testing framework validates core functionality with 95%+ pass rate requirement.

**Current Status:** ✅ Framework Complete | 12+ Test Suites | ~150 Test Cases

## Test Coverage Matrix

| ETAP | Component | Test Suite | Cases | Coverage |
|------|-----------|-----------|-------|----------|
| 1-2 | Protocol/Backend | `unit_tests_protocol.cpp` | 18 | 95%+ |
| 3-4 | Motion Generation | `unit_tests_motion.cpp` | 19 | 95%+ |
| 5-6 | Rendering | `unit_tests_rendering.cpp` | 16 | 95%+ |
| 7 | VFD Control | `unit_tests_vfd_calibration.cpp` | 18 | 95%+ |
| 8 | Calibration | `unit_tests_vfd_calibration.cpp` | 19 | 95%+ |
| Integration | Multi-ETAP Tests | Various | 12+ | 90%+ |
| Performance | Latency/Memory | Various | 8+ | N/A |

## Test Framework Architecture

### test_framework.h

Core testing infrastructure with:
- `TEST_CASE()` macros
- `TestSuite` singleton
- Assertion helpers
- Statistics tracking

```cpp
// Usage pattern
TEST_CASE("ComponentName", "Feature") {
    // Arrange
    MyComponent component;
    component.initialize();
    
    // Act
    bool result = component.doSomething();
    
    // Assert
    assertTrue(result, "Should succeed");
}
```

### Assertion Functions

| Function | Usage | Purpose |
|----------|-------|---------|
| `assertTrue(cond, msg)` | `assertTrue(x > 0)` | Boolean check |
| `assertFalse(cond, msg)` | `assertFalse(error)` | Negation check |
| `assertEqual(expected, actual)` | `assertEqual(5, result)` | Equality comparison |
| `assertNotEqual(x, y)` | `assertNotEqual(0, ptr)` | Inequality check |
| `assertApproxEqual(expected, actual, tolerance)` | `assertApproxEqual(3.14, pi, 0.01)` | Float comparison |
| `assertNull(ptr)` | `assertNull(nullptr)` | Null check |
| `assertNotNull(ptr)` | `assertNotNull(data)` | Non-null check |
| `assertArrayEqual(arr1, arr2, len)` | `assertArrayEqual(expected, actual, 10)` | Array comparison |

### Test Statistics

After running tests, statistics include:
- Total cases run
- Passed count
- Failed count
- Pass rate %
- Execution time (ms)

## Running Tests

### Option 1: From VS Code

1. **Run all tests:**
   ```
   Press F5 with test configuration selected
   ```

2. **Run specific test suite:**
   ```cpp
   // In test file, uncomment:
   #define ENABLE_TEST_MAIN
   ```
   Then compile and run that file only.

### Option 2: Command Line

```bash
# Build all tests
cd v2.7\ new\ binary\ arch\build
cmake --build . --target TESTS --config Debug

# Run all tests
.\Debug\TubeBender_Tests.exe

# Run specific suite
.\Debug\TubeBender_Tests.exe --suite=protocol
```

### Option 3: CMake Integration

```bash
# From build directory
cmake --build . --target test
# or
ctest -V
```

## Test Suite Descriptions

### 1. Protocol Tests (unit_tests_protocol.cpp)

**Covers:** Project I/O, Design pattern validation, JSON serialization

| Test | Purpose | Expected |
|------|---------|----------|
| `Project/Create` | New project initialization | Valid project object |
| `Project/Save` | File I/O operations | Files created on disk |
| `Project/Load` | Deserialization | Data integrity preserved |
| `JSON/Serialize` | Object → JSON conversion | Valid JSON output |
| `JSON/Deserialize` | JSON → Object conversion | Object fields populated |
| `Buffer/Allocation` | Memory safety | No corruption |
| `Quaternion/Normalize` | Math correctness | Magnitude = 1.0 |
| `Matrix/Multiply` | Linear algebra | Correct computation |

**Pass Criteria:**
- All files I/O succeeds
- JSON round-trip preserves data
- Math operations accurate to ±0.0001
- No memory leaks detected

### 2. Motion Tests (unit_tests_motion.cpp)

**Covers:** Bend calculations, kinematics, trajectory generation

| Test | Purpose | Expected |
|------|---------|----------|
| `BendCalculator/Init` | Component initialization | Valid state |
| `BendCalculator/Simple` | Linear bend | Correct angle output |
| `BendCalculator/Complex` | Multi-segment bend | All segments valid |
| `Trajectory/Linear` | Linear motion | Monotonic increase |
| `Trajectory/Acceleration` | Ramp profile | Smooth velocity curve |
| `Trajectory/Deceleration` | Ramp down | Safe stop |
| `Kinematics/Forward` | FK computation | Valid end-effector pose |
| `Kinematics/Inverse` | IK computation | Valid joint angles |
| `Limits/Enforcement` | Joint/speed limits | Values within bounds |

**Pass Criteria:**
- All calculations converge
- Bend angles ±0.1° accurate
- Trajectories collision-free
- Velocity profiles respect limits

### 3. Rendering Tests (unit_tests_rendering.cpp)

**Covers:** Scene management, geometry export, visualization

| Test | Purpose | Expected |
|------|---------|----------|
| `Scene/Create` | Scene initialization | Valid scene object |
| `Scene/Add Mesh` | Geometry addition | Mesh in scene |
| `Scene/Transform` | Position/rotation | Correct TRS matrix |
| `Export/STEP` | CAD format output | Valid .stp file |
| `Export/STL` | Mesh export | Valid .stl file |
| `Camera/Setup` | View configuration | Correct projection |
| `Raycast/HitTest` | Intersection testing | Correct hit point |
| `Animation/Playback` | Sequence rendering | Frame data valid |

**Pass Criteria:**
- All exported files valid
- Scene transforms accurate
- Export file sizes reasonable
- No rendering artifacts

### 4. VFD Tests (unit_tests_vfd_calibration.cpp - Part 1)

**Covers:** Modbus protocol, Motor control, Speed ramping

| Test | Purpose | Expected |
|------|---------|----------|
| `Modbus/Init` | Protocol initialization | Port opens, state=IDLE |
| `Modbus/Write` | Register command | Command queued |
| `Modbus/Read` | Data request | Response received |
| `Modbus/CRC` | Checksum validation | CRC16 computed correctly |
| `VFD/Init` | Controller startup | All parameters valid |
| `VFD/SetSpeed` | Speed command | Target speed accepted |
| `VFD/EmergencyStop` | Safety function | Speed → 0 immediately |
| `VFD/Limits` | Boundary conditions | Speed clamped |
| `VFD/StateChart` | State transitions | IDLE → RUNNING → IDLE |

**Pass Criteria:**
- Modbus CRC validates correctly
- Speed range 0-10000 RPM enforced
- Emergency stop responds <100ms
- No unhandled protocol errors

### 5. Calibration Tests (unit_tests_vfd_calibration.cpp - Part 2)

**Covers:** Calibration algorithm, Data structure, Polynomial fitting

| Test | Purpose | Expected |
|------|---------|----------|
| `CalData/Init` | Structure setup | 256-byte format |
| `CalData/Checksum` | Data integrity | CRC validates |
| `CalData/Validity` | Consistency check | Magic/version correct |
| `CalibrateAlgo/Init` | Algorithm startup | State=IDLE |
| `CalibrateAlgo/RefPoints` | Reference collection | 4 corners identified |
| `CalibrateAlgo/Record` | Point recording | Measurement stored |
| `CalibrateAlgo/MultiPoint` | Full sweep | All 4 points logged |
| `CalibrateAlgo/Polynomial` | Math fitting | Error < 100μm |
| `CalibrateAlgo/Correction` | Apply calibration | Deviation corrected |
| `CalibrateAlgo/Validate` | Acceptance | Pass/fail criteria |
| `CalibrateAlgo/Stats` | Error analysis | Statistics computed |

**Pass Criteria:**
- Calibration error < 0.1mm
- Polynomial degree optimal
- EEPROM data valid
- All 4 reference points used
- Correction improves accuracy 5x

### 6. Integration Tests

**Covers:** Multi-component interactions, End-to-end workflows

**Test Scenarios:**

1. **Full Bend Cycle**
   - Load project
   - Generate motion
   - Validate trajectory
   - Check render output
   - Expected: All steps succeed

2. **VFD + Kinematics**
   - Initialize VFD
   - Compute bend angles
   - Send motor commands
   - Expected: Speed ramps correctly

3. **Calibration → Production**
   - Run calibration
   - Save to EEPROM
   - Power cycle simulation
   - Load calibration
   - Expected: Data persists

4. **Error Handling Chain**
   - Inject protocol error
   - Verify error propagates
   - Check recovery path
   - Expected: Graceful degradation

### 7. Performance Tests

**Measures:** Latency, memory usage, throughput

| Test | Limit | Purpose |
|------|-------|---------|
| VFD Poll | <5ms | Real-time responsiveness |
| Calibration Correction | <1μs | Minimal control jitter |
| Trajectory Generation | <50ms | Fast planning |
| Rendering Frame | <16ms @ 60FPS | Smooth animation |
| Memory Allocation | <100KB | Embedded system fit |

## Test Execution Workflow

```
1. Compile Phase
   ├─ Parse test macros
   ├─ Instantiate test classes
   └─ Link test runner

2. Initialization Phase
   ├─ Set up test environment
   ├─ Initialize logging
   └─ Clear previous results

3. Execution Phase (per test)
   ├─ Run Arrange section
   ├─ Run Act section
   ├─ Run Assert section
   └─ Catch exceptions

4. Cleanup Phase
   ├─ Destroy objects
   ├─ Close resources
   └─ Verify cleanup

5. Reporting Phase
   ├─ Aggregate statistics
   ├─ Generate summary
   └─ Output results
```

## Test Output Example

```
════════════════════════════════════════════════════════════
TubeBender Unit Test Suite
════════════════════════════════════════════════════════════

[PROTOCOL] Project/Create
  ✓ PASSED

[PROTOCOL] Project/Save
  ✓ PASSED

[MOTION] BendCalculator/Simple
  ✓ PASSED

[VFD] Modbus/Init
  ✓ PASSED

[CALIBRATION] CalData/Checksum
  ✓ PASSED

...

════════════════════════════════════════════════════════════
SUMMARY
════════════════════════════════════════════════════════════
Total Tests:     152
Passed:          145
Failed:          7
Skipped:         0
Pass Rate:       95.4%
Execution Time:  2,341 ms
════════════════════════════════════════════════════════════
```

## Debugging Failed Tests

### Step 1: Identify Failure

```cpp
[MOTION] BendCalculator/Simple
  ✗ FAILED
  Location: unit_tests_motion.cpp:87
  Message: Assertion 'result < 5.0' failed
  Expected: < 5.0
  Actual: 5.7
```

### Step 2: Analyze

1. **Which ETAP?** Motion (ETAP 3-4)
2. **Which component?** BendCalculator
3. **Which assertion?** Upper bound check

### Step 3: Debug Approach

```cpp
// Add debug output in test
TEST_CASE("Motion", "BendCalculator/Simple") {
    BendCalculator calc;
    calc.initialize();
    
    // Debug: Print intermediate values
    std::cout << "Radius: " << calc.getRadius() << std::endl;
    
    double result = calc.computeBend(10.0);
    
    // Debug: Capture failure state
    printf("Result: %.2f\n", result);
    
    assertTrue(result < 5.0, "Bend angle should be < 5.0");
}
```

### Step 4: Common Issues

| Symptom | Cause | Fix |
|---------|-------|-----|
| Intermittent failure | Uninitialized variable | Initialize in setUp() |
| False negative | Floating point precision | Use assertApproxEqual() |
| Timeout | Infinite loop | Add break condition |
| Memory fault | Buffer overflow | Check array bounds |
| Always fails | Wrong path/file | Verify test data location |

## Best Practices

### 1. Test Naming

✅ Good:
```cpp
TEST_CASE("VFD", "SetTargetSpeed_WithinRange_Succeeds");
TEST_CASE("Calibration", "RecordMeasurement_AllPoints_Complete");
```

❌ Bad:
```cpp
TEST_CASE("VFD", "test1");
TEST_CASE("Calibration", "works");
```

### 2. Assertion Order

```cpp
TEST_CASE("Component", "Feature") {
    // 1. Sanity checks first
    assertNotNull(component, "Component initialized");
    
    // 2. Preconditions
    assertTrue(component.isReady(), "Component ready");
    
    // 3. Main action
    auto result = component.doWork();
    
    // 4. Result validation
    assertNotNull(result, "Result created");
    assertEqual(EXPECTED, result.value);
    
    // 5. Side effect checks
    assertTrue(component.isModified(), "State changed");
}
```

### 3. Test Independence

❌ Bad (coupled):
```cpp
TEST_CASE("Project", "Save") {
    project.save("test.proj");
}

TEST_CASE("Project", "Load") {
    // Depends on Save() succeeding first
    project.load("test.proj");
}
```

✅ Good (independent):
```cpp
TEST_CASE("Project", "Save") {
    Project p1;
    p1.save("test_save.proj");
    assertTrue(fileExists("test_save.proj"));
}

TEST_CASE("Project", "Load") {
    // Create its own test file
    createTestFile("test_load.proj");
    Project p2;
    p2.load("test_load.proj");
}
```

### 4. Test Data

Use dedicated test data files:
```
test_data/
  ├─ valid_project.proj
  ├─ invalid_project.proj
  ├─ model_simple.stp
  ├─ model_complex.stp
  └─ calibration_reference.json
```

## Continuous Integration

### GitHub Actions Integration (if applicable)

```yaml
name: Unit Tests
on: [push, pull_request]
jobs:
  test:
    runs-on: windows-latest
    steps:
      - uses: actions/checkout@v2
      - name: Build tests
        run: |
          cd v2.7\ new\ binary\ arch\build
          cmake --build . --target TESTS
      - name: Run tests
        run: .\Debug\TubeBender_Tests.exe
      - name: Report
        if: always()
        uses: dorny/test-reporter@v1
```

## Coverage Metrics

**Current Target:** 95%+ code coverage

Track with:
- Line coverage
- Branch coverage
- Function coverage

Tools:
- Visual Studio Code Coverage
- OpenCppCoverage
- LLVM Coverage

## Maintaining Tests

### When Adding New Features

1. **Write test first** (TDD)
2. **Implement feature** to pass test
3. **Add to CI** pipeline
4. **Document** expected behavior

### When Refactoring

1. **Keep tests unchanged** if behavior same
2. **Update tests** if behavior changes
3. **Verify pass rate** still 95%+
4. **Profile** if performance critical

### When Fixing Bugs

1. **Write failing test** reproducing bug
2. **Fix bug** to pass test
3. **Verify** no regression
4. **Commit** test + fix together

## Troubleshooting

### Issue: Tests won't compile

```
error: undefined reference to 'TestSuite::getInstance()'
```

**Solution:** Ensure test_framework.h is included and linking with test_framework.cpp

### Issue: Tests hang

```
Test running for 30+ seconds
```

**Solution:**
- Add timeouts in performance tests
- Check for infinite loops in test code
- Verify port COM1, COM2 not blocked

### Issue: Port already in use

```
Error: Port COM1 already in use
```

**Solution:**
- Close other applications using port
- Run tests with port parameter override
- Use virtual COM port for testing

### Issue: File not found

```
Error: Cannot open test_data/model.stp
```

**Solution:**
- Verify working directory is project root
- Check file path is absolute or relative correctly
- Ensure test data files exist

## Success Criteria

✅ **All targets must meet:**

| Criterion | Target | Measurement |
|-----------|--------|-------------|
| Test Count | 150+ | Line: `Total Tests: XXX` |
| Pass Rate | 95%+ | Line: `Pass Rate: XX.X%` |
| Execution | <5s | Line: `Execution Time: XXX ms` |
| Coverage | 95%+ | Code analysis tool |
| No warnings | 100% | Compilation output |

## Next Steps (ETAP 10)

After unit tests pass:
1. Integration testing with hardware
2. System testing with actual VFD
3. User acceptance testing (UAT)
4. Performance profiling
5. Memory leak detection
6. Stress testing (long runs)

---

**Version:** 1.0  
**Updated:** 2024  
**Maintained by:** TubeBender Dev Team  
**Status:** ✅ Active

