# Tests

The tests are Python scripts that start movid, drive it over the HTTP API and
stop it again. You don't need a running instance.

```sh
./run.sh test                         # from the project root, uses uv
```

or, with `requests` installed in your own Python:

```sh
cd tests
make integration
```

| Path                                      | What it covers                          |
|-------------------------------------------|-----------------------------------------|
| `integration/test_api.py`                 | the HTTP API: create, connect, set, start/stop |
| `integration/test_tracking_pipeline.py`   | a blob tracking pipeline end to end     |
| `ui/test_gui.html`                        | quick checks of the GUI, open in a browser |
| `unit/`                                   | C++ unit tests — currently not built    |

`../test_startstop.sh` repeatedly starts and stops a pipeline, which is useful
when chasing teardown crashes.
