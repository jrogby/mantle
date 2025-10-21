# Makefile for Movid - Wrapper around SCons build system
# This provides convenient shortcuts for common build tasks

.PHONY: all clean debug install help contrib test

# Default target
all:
	@echo "Building Movid..."
	scons

# Build in debug mode
debug:
	@echo "Building Movid in debug mode..."
	scons mode=debug

# Clean build artifacts
clean:
	@echo "Cleaning build artifacts..."
	scons -c
	rm -f movid
	rm -f *.o
	rm -f *.a
	rm -rf build/

# Clean and rebuild contrib libraries
clean-contrib:
	@echo "Cleaning and rebuilding contrib libraries..."
	scons --clean-contrib

# Full clean including contrib
distclean: clean
	@echo "Deep cleaning including contrib..."
	cd contrib && $(MAKE) clean || true
	rm -rf .sconf_temp/
	rm -f .sconsign.dblite
	rm -f config.log

# Install (requires root/admin privileges on most systems)
install: all
	@echo "Installing Movid..."
	@if [ -d "/usr/local/bin" ]; then \
		cp movid /usr/local/bin/; \
		echo "Installed to /usr/local/bin/movid"; \
	else \
		echo "Error: /usr/local/bin does not exist"; \
		exit 1; \
	fi

# Run the daemon
run: all
	@echo "Running Movid..."
	./movid

# Display help information
help:
	@echo "Movid Build System"
	@echo "=================="
	@echo ""
	@echo "Available targets:"
	@echo "  make          - Build Movid in normal mode"
	@echo "  make all      - Same as 'make'"
	@echo "  make debug    - Build Movid in debug mode"
	@echo "  make clean    - Remove build artifacts"
	@echo "  make distclean - Deep clean including contrib and SCons cache"
	@echo "  make clean-contrib - Clean and rebuild contrib libraries"
	@echo "  make install  - Install Movid to /usr/local/bin (requires sudo)"
	@echo "  make run      - Build and run Movid"
	@echo "  make help     - Display this help message"
	@echo ""
	@echo "Build options:"
	@echo "  OPENCV_DIR=<path>  - Set OpenCV directory (Windows only)"
	@echo ""
	@echo "Examples:"
	@echo "  make"
	@echo "  make debug"
	@echo "  sudo make install"
	@echo ""
	@echo "For more advanced options, use SCons directly:"
	@echo "  scons --help"
