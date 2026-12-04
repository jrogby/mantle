# Tests

Python integration tests. Each script starts `build/movid` itself (log in
`build/test-logs/`), drives it over the HTTP API and stops it again.

```sh
./run.sh test        # build if needed, run all tests (uses uv)
```

| Path                                    | What it covers                                  |
|-----------------------------------------|-------------------------------------------------|
| `integration/movid_proc.py`             | start/stop helper shared by the tests           |
| `integration/test_api.py`               | the HTTP API: create, connect, set, start/stop  |
| `integration/test_tracking_pipeline.py` | blob tracking pipeline (`fixtures/tracking.txt`) end to end |
| `fixtures/`                             | pipelines used by tests, including invalid ones |
