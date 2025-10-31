# Movid Test Suite Makefile
# Convenient commands for running all tests

.PHONY: all unit integration ui clean help check-server

# Colors for output
GREEN=\033[0;32m
BLUE=\033[0;34m
RED=\033[0;31m
YELLOW=\033[1;33m
NC=\033[0m # No Color

all: check-server integration ui

help:
	@echo "$(BLUE)Movid Test Suite$(NC)"
	@echo "================"
	@echo ""
	@echo "$(GREEN)Tests are now fully automated!$(NC)"
	@echo "No need to manually start Movid - tests handle it automatically."
	@echo ""
	@echo "Targets:"
	@echo "  $(GREEN)make integration$(NC) - Run Python integration tests (RECOMMENDED)"
	@echo "  $(GREEN)make ui$(NC)          - Open UI tests in browser"
	@echo "  $(GREEN)make all$(NC)         - Run all automated tests"
	@echo "  $(GREEN)make clean$(NC)       - Clean build artifacts"
	@echo ""
	@echo "Deprecated:"
	@echo "  make unit        - C++ tests (DISABLED - library issues)"
	@echo "  make check-server - No longer needed (tests start Movid)"
	@echo ""
	@echo "Prerequisites:"
	@echo "  - Python 3.8+ with requests: pip3 install requests"
	@echo "  - Movid built: cd .. && make"

unit:
	@echo "$(RED)C++ Unit Tests are currently disabled$(NC)"
	@echo "$(YELLOW)Reason: Library compatibility issues (gtest, ptypes, OpenCV)$(NC)"
	@echo ""
	@echo "Use integration tests instead:"
all: integration ui

integration:
	@echo "$(BLUE)Running Python Integration Tests...$(NC)"
	@echo "$(YELLOW)Tests will automatically start and stop Movid$(NC)"
	@echo ""
	@echo "$(BLUE)Testing API endpoints...$(NC)"
	@python3 integration/test_api.py
	@echo ""
	@echo "$(BLUE)Testing tracking pipeline...$(NC)"
	@python3 integration/test_tracking_pipeline.py
	@echo "$(GREEN)✓ Integration tests complete$(NC)"

ui:
	@echo "$(BLUE)Opening UI Tests...$(NC)"
	@echo "Opening http://127.0.0.1:7500/tests/ui/test_gui.html"
	@open ui/test_gui.html || xdg-open ui/test_gui.html || echo "$(RED)Please open ui/test_gui.html manually$(NC)"

clean:
	@echo "$(BLUE)Cleaning test build artifacts...$(NC)"
	@rm -rf ../build/tests
	@echo "$(GREEN)✓ Clean complete$(NC)"

# Quick tests (no build, just run)
quick-integration:
	@python3 integration/test_api.py

quick-tracking:
	@python3 integration/test_tracking_pipeline.py

# Check if Movid is running
check-server:
	@curl -s http://127.0.0.1:7500/factory/list > /dev/null && \
		echo "$(GREEN)✓ Movid server is running$(NC)" || \
		echo "$(RED)✗ Movid server not running on port 7500$(NC)"
