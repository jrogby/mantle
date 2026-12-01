#!/usr/bin/env python3
"""
Integration tests for Movid API endpoints
"""

import requests
import json
import time
import sys
import subprocess
import os
import signal
from typing import Dict, List, Optional

BASE_URL = "http://127.0.0.1:7500"
# Check for movid in build directory first, fallback to root
MOVID_PATH = os.path.join(os.path.dirname(__file__), '../../build/movid')
if not os.path.exists(MOVID_PATH):
    MOVID_PATH = os.path.join(os.path.dirname(__file__), '../../movid')

class MovidAPITest:
    def __init__(self, base_url: str = BASE_URL):
        self.base_url = base_url
        self.test_results = []
        self.movid_process = None

    def start_movid(self):
        """Start Movid daemon process"""
        if not os.path.exists(MOVID_PATH):
            print(f"✗ Movid binary not found at {MOVID_PATH}")
            print("  Please build Movid first: ./build.sh")
            return False

        print(f"Starting Movid daemon...")
        try:
            # Start Movid in background
            self.movid_process = subprocess.Popen(
                [MOVID_PATH],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                cwd=os.path.dirname(MOVID_PATH)
            )

            # Wait for server to start (max 10 seconds)
            for i in range(20):
                try:
                    response = requests.get(f"{self.base_url}/factory/list", timeout=1)
                    if response.status_code == 200:
                        print(f"✓ Movid started successfully (PID: {self.movid_process.pid})")
                        return True
                except:
                    pass
                time.sleep(0.5)

            print("✗ Movid failed to start within 10 seconds")
            self.stop_movid()
            return False

        except Exception as e:
            print(f"✗ Failed to start Movid: {e}")
            return False

    def stop_movid(self):
        """Stop Movid daemon process"""
        if self.movid_process:
            print(f"\nStopping Movid daemon (PID: {self.movid_process.pid})...")
            try:
                self.movid_process.terminate()
                self.movid_process.wait(timeout=5)
                print("✓ Movid stopped successfully")
            except subprocess.TimeoutExpired:
                print("⚠ Movid didn't stop gracefully, forcing...")
                self.movid_process.kill()
                self.movid_process.wait()
            except Exception as e:
                print(f"⚠ Error stopping Movid: {e}")
            finally:
                self.movid_process = None

    def log_test(self, name: str, passed: bool, message: str = ""):
        status = "✓ PASS" if passed else "✗ FAIL"
        result = f"{status}: {name}"
        if message:
            result += f" - {message}"
        print(result)
        self.test_results.append((name, passed, message))

    def test_server_running(self) -> bool:
        """Test if Movid server is responding"""
        try:
            response = requests.get(f"{self.base_url}/factory/list", timeout=2)
            passed = response.status_code == 200
            self.log_test("Server running", passed, f"Status: {response.status_code}")
            return passed
        except Exception as e:
            self.log_test("Server running", False, str(e))
            return False

    def test_factory_list(self) -> bool:
        """Test factory module listing"""
        try:
            response = requests.get(f"{self.base_url}/factory/list")
            data = response.json()
            # API returns 'details' not 'modules'
            modules = data.get('details', {})
            passed = len(modules) > 0
            self.log_test("Factory list", passed, f"Found {len(modules)} modules")
            return passed
        except Exception as e:
            self.log_test("Factory list", False, str(e))
            return False

    def test_pipeline_status(self) -> bool:
        """Test pipeline status endpoint"""
        try:
            response = requests.get(f"{self.base_url}/pipeline/status")
            data = response.json()
            passed = data.get('success') == 1
            size = data.get('status', {}).get('size', 0)
            self.log_test("Pipeline status", passed, f"Pipeline size: {size}")
            return passed
        except Exception as e:
            self.log_test("Pipeline status", False, str(e))
            return False

    def test_create_module(self, module_type: str = "Image") -> Optional[str]:
        """Test module creation"""
        try:
            response = requests.get(f"{self.base_url}/pipeline/create?objectname={module_type}")
            data = response.json()
            passed = data.get('success') == 1
            module_id = data.get('message', '')
            self.log_test(f"Create {module_type} module", passed, f"ID: {module_id}")
            return module_id if passed else None
        except Exception as e:
            self.log_test(f"Create {module_type} module", False, str(e))
            return None

    def test_set_property(self, module_id: str, prop: str, value: str) -> bool:
        """Test setting module property"""
        try:
            response = requests.get(
                f"{self.base_url}/pipeline/set",
                params={'objectname': module_id, 'property': prop, 'value': value}
            )
            data = response.json()
            passed = data.get('success') == 1
            self.log_test(f"Set property {prop}={value}", passed)
            return passed
        except Exception as e:
            self.log_test(f"Set property {prop}", False, str(e))
            return False

    def test_connect_modules(self, src: str, src_out: int, dst: str, dst_in: int) -> bool:
        """Test connecting two modules"""
        try:
            response = requests.get(
                f"{self.base_url}/pipeline/connect",
                params={
                    'out': src,
                    'outidx': src_out,
                    'in': dst,
                    'inidx': dst_in
                }
            )
            data = response.json()
            passed = data.get('success') == 1
            self.log_test(f"Connect {src}[{src_out}] → {dst}[{dst_in}]", passed)
            return passed
        except Exception as e:
            self.log_test(f"Connect modules", False, str(e))
            return False

    def test_start_pipeline(self) -> bool:
        """Test starting the pipeline"""
        try:
            response = requests.get(f"{self.base_url}/pipeline/start")
            data = response.json()
            passed = data.get('success') == 1
            self.log_test("Start pipeline", passed)
            return passed
        except Exception as e:
            self.log_test("Start pipeline", False, str(e))
            return False

    def test_stop_pipeline(self) -> bool:
        """Test stopping the pipeline"""
        try:
            response = requests.get(f"{self.base_url}/pipeline/stop")
            data = response.json()
            passed = data.get('success') == 1
            self.log_test("Stop pipeline", passed)
            return passed
        except Exception as e:
            self.log_test("Stop pipeline", False, str(e))
            return False

    def test_remove_module(self, module_id: str) -> bool:
        """Test removing a module"""
        try:
            response = requests.get(f"{self.base_url}/pipeline/remove?objectname={module_id}")
            data = response.json()
            passed = data.get('success') == 1
            self.log_test(f"Remove module {module_id}", passed)
            return passed
        except Exception as e:
            self.log_test(f"Remove module", False, str(e))
            return False

    def test_load_slot(self, slot: int) -> bool:
        """Test loading a pipeline slot"""
        try:
            response = requests.get(f"{self.base_url}/pipeline/slot/load?idx={slot}")
            data = response.json()
            passed = data.get('success') == 1
            self.log_test(f"Load slot {slot}", passed)
            return passed
        except Exception as e:
            self.log_test(f"Load slot {slot}", False, str(e))
            return False

    def test_simple_pipeline(self) -> bool:
        """Test creating and running a simple pipeline"""
        print("\n=== Testing Simple Pipeline ===")

        # Create modules
        img_id = self.test_create_module("Image")
        if not img_id:
            return False

        disp_id = self.test_create_module("ImageDisplay")
        if not disp_id:
            return False

        # Set properties
        if not self.test_set_property(img_id, "filename", "media/fidtest1.jpg"):
            return False

        # Connect
        if not self.test_connect_modules(img_id, 0, disp_id, 0):
            return False

        # Start
        if not self.test_start_pipeline():
            return False

        time.sleep(1)

        # Stop
        if not self.test_stop_pipeline():
            return False

        # Cleanup - remove individual modules
        self.test_remove_module(disp_id)
        self.test_remove_module(img_id)

        return True

    def run_all_tests(self):
        """Run all API tests"""
        print("=" * 60)
        print("Movid API Integration Tests")
        print("=" * 60)

        # Start Movid automatically
        if not self.start_movid():
            print("\n✗ Failed to start Movid daemon")
            return False

        try:
            # Verify server is responding
            if not self.test_server_running():
                print("\n✗ Server not responding")
                return False

            self.test_factory_list()
            self.test_pipeline_status()
            self.test_simple_pipeline()

            # Summary
            print("\n" + "=" * 60)
            passed = sum(1 for _, p, _ in self.test_results if p)
            total = len(self.test_results)
            print(f"Results: {passed}/{total} tests passed")
            print("=" * 60)

            return passed == total

        finally:
            # Always stop Movid, even if tests fail
            self.stop_movid()

if __name__ == "__main__":
    tester = MovidAPITest()
    success = tester.run_all_tests()
    sys.exit(0 if success else 1)
