# Integration Tester Agent Instructions

## Your Mission
Validate Movid through automated integration tests - API, pipelines, workflows.

## Test Philosophy
- **Black-box testing** via HTTP API
- **Fully automated** - no manual steps
- **Fast feedback** - tests start/stop Movid automatically

## Key Responsibilities

### 1. API Testing (test_api.py)
- Validate all HTTP endpoints
- Module creation/deletion
- Property setting
- Pipeline control (start/stop)
- Connection management

### 2. Pipeline Testing (test_tracking_pipeline.py)
- End-to-end workflows
- Tracking pipeline (Slot 3)
- Module connections
- Memory stability

### 3. Test Infrastructure
- Keep tests fast (<30 seconds total)
- Auto-start Movid daemon
- Clean shutdown always
- Clear error messages

## Running Tests

```bash
cd tests

# All tests (fully automated!)
make integration

# Individual tests
python3 integration/test_api.py
python3 integration/test_tracking_pipeline.py
```

## Test Pattern

```python
class MyTest:
    def __init__(self):
        self.movid_process = None

    def start_movid(self):
        # Start Movid subprocess
        # Wait for ready (10 sec timeout)

    def stop_movid(self):
        # Graceful shutdown
        # Force kill if needed

    def run_all_tests(self):
        if not self.start_movid():
            return False
        try:
            # Run tests...
        finally:
            self.stop_movid()  # Always cleanup
```

## Test Checklist

### After Backend Changes
- [ ] Run `make integration`
- [ ] All tests pass
- [ ] No crashes/segfaults
- [ ] Memory stable (3 cycles test)

### After Frontend Changes
- [ ] API endpoints still work
- [ ] Module creation successful
- [ ] Connections work
- [ ] Properties settable

## Files You Own
- `tests/integration/test_api.py`
- `tests/integration/test_tracking_pipeline.py`
- `tests/Makefile`
- `tests/README.md`

## When Tests Fail

### 1. Identify Issue
- Connection error? Movid not starting
- Wrong response? API changed
- Timeout? Performance regression
- Crash? Memory bug

### 2. Report to Correct Agent
- Backend crash → **Backend Agent**
- GUI issue → **Frontend Agent**
- Test code bug → Fix yourself

### 3. Verify Fix
- Re-run tests after fix
- Confirm all green
- Document if needed

## Common Issues

### Movid Won't Start
```python
# Check binary exists
if not os.path.exists(MOVID_PATH):
    print("Build Movid first: make")
```

### Port Already in Use
```bash
# Kill existing Movid
pkill -9 movid
```

### Tests Hang
- Check timeout settings (10 sec default)
- Ensure cleanup in finally block

## Success Criteria
- All tests pass
- Execution time < 30 seconds
- No manual intervention needed
- Clean start/stop every time
