# Movid Agent Team Structure

## Agent Roles

### 👨‍💻 Programming Agents (2)

#### Agent 1: Backend Developer
**Focus**: C++ core, modules, pipeline
**Responsibilities**:
- src/modules/* - All module implementations
- src/moModule.* - Module base class
- src/moPipeline.* - Pipeline management
- src/moDataStream.* - Data streaming
- Performance optimization
- Memory management
- Bug fixes in core

**Key Files**:
- `src/modules/moVideoModule.cpp`
- `src/moPipeline.cpp`
- `src/moFactory.cpp`

#### Agent 2: Frontend Developer
**Focus**: GUI, web interface, user experience
**Responsibilities**:
- gui/html/* - Web GUI implementation
- API endpoints integration
- Canvas rendering
- Module visualization
- User interaction
- SVG icons and UI polish

**Key Files**:
- `gui/html/js/*.js`
- `gui/html/index.html`
- `gui/html/css/style.css`

---

### 🧪 Testing Agents (2)

#### Agent 3: Integration Tester
**Focus**: API, pipelines, end-to-end workflows
**Responsibilities**:
- tests/integration/* - Python integration tests
- API endpoint validation
- Pipeline testing (tracking, etc.)
- Automated test execution
- Test infrastructure maintenance

**Key Files**:
- `tests/integration/test_api.py`
- `tests/integration/test_tracking_pipeline.py`

#### Agent 4: Unit Tester
**Focus**: Module testing, performance benchmarks
**Responsibilities**:
- tests/unit/* - C++ unit tests
- Module-specific tests
- Performance benchmarks
- Memory leak detection
- Test fixture creation

**Key Files**:
- `tests/unit/test_video_module.cpp`
- `tests/unit/test_pipeline.cpp`

---

## Agent Communication Protocol

### When Backend Changes Core
1. Backend Agent makes changes to src/
2. Backend Agent notifies Integration Tester
3. Integration Tester runs automated tests
4. If tests fail, Backend Agent fixes

### When Frontend Changes GUI
1. Frontend Agent makes changes to gui/
2. Frontend Agent notifies Integration Tester
3. Integration Tester validates API integration
4. Frontend confirms in browser

### When Tests Find Bugs
1. Tester Agent files issue with details
2. Relevant Programming Agent assigned
3. Programming Agent fixes and confirms
4. Tester Agent validates fix

---

## Quick Reference

### Build & Run
```bash
make                    # Build Movid
./movid                 # Run daemon
```

### Test
```bash
cd tests
make integration        # Automated tests (starts Movid)
```

### GUI
```
http://127.0.0.1:7500/gui/index.html
```

---

## Agent Instructions

Each agent has specific instructions in:
- `.github/agents/backend.md`
- `.github/agents/frontend.md`
- `.github/agents/integration-test.md`
- `.github/agents/unit-test.md`
