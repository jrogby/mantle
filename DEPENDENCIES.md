# Movid Dependencies

## Modern External Dependencies (via Homebrew)

### Required
- **OpenCV 4.x+** - Computer vision library with Metal backend
  ```bash
  brew install opencv
  ```

- **libevent 2.1+** - Event notification library (replacing bundled 1.4.13)
  ```bash
  brew install libevent
  ```

- **cJSON** - Lightweight JSON parser
  ```bash
  brew install cjson
  ```

### Optional (for full functionality)
- **oscpack** - OSC (Open Sound Control) library (alternative to WOscLib)
  ```bash
  brew install oscpack
  ```

## Custom/Bundled Dependencies (contrib/)

These remain in contrib/ as they are custom or not easily available via package managers:

- **libfidtrack** - Fiducial tracking library (custom implementation)
- **bitmap_munkres** - Hungarian algorithm for blob tracking
- **WOscLib** - OSC library (could be replaced with oscpack in future)
- **ptypes-2.1.1** - Portable types library for threading/mutex (TODO: migrate to C++17 std::thread/mutex)

## Removed Dependencies

- **XgetOpt** - Not needed on macOS (POSIX getopt available)
- **Old libevent 1.4.13** - Replaced by system libevent 2.1+
- **Old bundled cJSON** - Replaced by system cJSON

## Future Modernization (TODO)

- Replace ptypes threading with C++17 `std::thread`, `std::mutex`, `std::condition_variable`
- Consider replacing WOscLib with oscpack from Homebrew

## Installation Script

```bash
#!/bin/bash
# Install all dependencies via Homebrew

echo "Installing Movid dependencies..."
brew install opencv libevent cjson

echo "Optional: Install OSC library"
brew install oscpack

echo "Done! Run 'make' to build Movid."
```
