# Movid Tests - Quick Start Guide

## TL;DR - How to Run Tests Right Now

### ✨ Fully Automated - Just Run!

```bash
cd /Users/jonatan/Projekt/Movid/tests

# Run all tests (Movid starts/stops automatically!)
make integration

# Or run specific tests:
python3 integration/test_api.py
python3 integration/test_tracking_pipeline.py
```

**That's it!** No need to manually start Movid - tests handle everything automatically.

### What Happens Automatically
1. ✅ Tests start Movid daemon in background
2. ✅ Tests wait for Movid to be ready
3. ✅ Tests run all validations
4. ✅ Tests stop Movid daemon (even if tests fail)
5. ✅ Clean exit with proper status codes

## What Tests Are Working?

✅ **Python Integration Tests** (RECOMMENDED)
- `test_api.py` - HTTP API endpoint validation
- `test_tracking_pipeline.py` - Complete tracking pipeline tests
- **Status**: Fully working, just needs Movid running

✅ **UI Tests** (RECOMMENDED)
- `test_gui.html` - Browser-based GUI 2.0 tests
- **Status**: Fully working, open in browser

❌ **C++ Unit Tests** (DISABLED)
- `test_video_module.cpp` - Video module tests
- `test_pipeline.cpp` - Pipeline tests
- **Status**: Compilation works but runtime has library compatibility issues
- **Reason**: gtest dynamic library conflicts with OpenCV C++ library
- **TODO**: Needs static linking or library path fixes

## Test Output Examples

### Successful Integration Test
```
============================================================
Movid API Integration Tests
============================================================
✓ PASS: Server running - Status: 200
✓ PASS: Factory list - Found 31 modules
✓ PASS: Pipeline status
...
Results: 11/11 tests passed
============================================================
```

### Successful Tracking Test
```
============================================================
Movid Tracking Pipeline Integration Tests
============================================================
✓ PASS: Load tracking slot 3
✓ PASS: All modules present - Found: v, g, t, b, tr, tu
...
Results: 8/8 tests passed
============================================================
```

## Common Issues & Solutions

### Issue: "Connection refused" or "Server not running"
**Solution**: Start Movid first!
```bash
# Terminal 1:
./movid

# Terminal 2 (after Movid starts):
cd tests && make integration
```

### Issue: "ModuleNotFoundError: No module named 'requests'"
**Solution**: Install requests module
```bash
pip3 install requests
```

### Issue: C++ tests fail with library errors
**Solution**: Use integration tests instead - they're more reliable
```bash
make integration
```

## Test Coverage Summary

| Test Suite | Status | Coverage | Notes |
|------------|--------|----------|-------|
| API Integration | ✅ Working | 11 tests | HTTP endpoints |
| Tracking Pipeline | ✅ Working | 8 tests | Slot 3 validation |
| UI Tests | ✅ Working | 12 tests | Browser-based |
| Video Module Unit | ⚠️ Disabled | 10 tests | Library issues |
| Pipeline Unit | ⚠️ Disabled | 11 tests | API mismatch |

**Total Working Tests**: 31 tests (integration + UI)
**Total Disabled Tests**: 21 tests (C++ unit tests)

## Recommended Workflow

1. **Before making changes**: Run `make check-server` then `make integration`
2. **After fixing a bug**: Run relevant integration test
3. **Before committing**: Run `make all` to validate everything

## Next Steps to Fix C++ Tests

1. **Option A**: Static link gtest
   - Update CMakeLists.txt to use static gtest libraries
   - Avoid dynamic library version conflicts

2. **Option B**: Use system gtest
   - Install gtest via homebrew: `brew install googletest`
   - Update CMakeLists.txt to use homebrew's gtest

3. **Option C**: Simplify tests
   - Remove dependency on actual moModule classes
   - Create mock objects for testing
   - Focus on API contract testing

## Need Help?

- Check `tests/README.md` for detailed documentation
- View `tests/IMPLEMENTATION_SUMMARY.md` for architecture details
- Look at test file comments for specific test purposes

---

**Last Updated**: November 2024
**Status**: Integration & UI tests working, C++ tests need fixing
