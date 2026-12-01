# Tests

Automated testing for Movid.

## Run Tests

```bash
make integration        # All tests (fully automated)
```

Tests automatically start/stop Movid - no manual setup needed.

## Test Suites

### Integration (Python)
- `test_api.py` - HTTP API validation
- `test_tracking_pipeline.py` - Pipeline workflows
- **Status**: ✅ Working

### Unit (C++)
- `test_video_module.cpp` - Video module
- `test_pipeline.cpp` - Pipeline management
- **Status**: ⚠️ Disabled (library issues)

### UI (Browser)
- `test_gui.html` - GUI validation
- **Status**: ✅ Working

## Requirements
- Python 3.8+
- `pip3 install requests`

## Files
- `integration/` - Python tests
- `unit/` - C++ tests (WIP)
- `ui/` - Browser tests
- `fixtures/` - Test data
- `Makefile` - Test runner

---

**For detailed instructions**, see:
- Integration testing: `.github/agents/integration-test.md`
- Unit testing: `.github/agents/unit-test.md`
