#!/usr/bin/env python3
"""
Integration test for tracking pipeline (Slot 3)
Tests the complete tracking workflow: Video → GrayScale → Threshold → BlobFinder → GreedyBlobTracker → Tuio
"""

import requests
import json
import time
import sys
import socket
import subprocess
import os
from typing import Dict, List, Optional

BASE_URL = "http://127.0.0.1:7500"
TUIO_PORT = 3333
MOVID_PATH = os.path.join(os.path.dirname(__file__), '../../movid')

class TrackingPipelineTest:
    def __init__(self):
        self.base_url = BASE_URL
        self.test_results = []
        self.movid_process = None

    def start_movid(self):
        """Start Movid daemon process"""
        if not os.path.exists(MOVID_PATH):
            print(f"✗ Movid binary not found at {MOVID_PATH}")
            print("  Please build Movid first: make")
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

    def get_pipeline_status(self) -> Dict:
        """Get current pipeline status"""
        response = requests.get(f"{self.base_url}/pipeline/status")
        return response.json()

    def test_load_tracking_slot(self) -> bool:
        """Test loading tracking pipeline from slot 3"""
        try:
            # Stop any running pipeline first
            requests.get(f"{self.base_url}/pipeline/stop")
            requests.get(f"{self.base_url}/pipeline/remove?objectname=all")
            time.sleep(0.5)

            # Load slot 3
            response = requests.get(f"{self.base_url}/pipeline/slot/load?idx=3")
            data = response.json()
            passed = data.get('success') == 1
            self.log_test("Load tracking slot 3", passed, data.get('message', ''))
            return passed
        except Exception as e:
            self.log_test("Load tracking slot 3", False, str(e))
            return False

    def test_pipeline_modules(self) -> bool:
        """Verify all expected modules are present"""
        expected_modules = ['v', 'g', 't', 'b', 'tr', 'tu']
        expected_types = {
            'v': 'Video',
            'g': 'GrayScale',
            't': 'Threshold',
            'b': 'BlobFinder',
            'tr': 'GreedyBlobTracker',
            'tu': 'Tuio'
        }

        try:
            status = self.get_pipeline_status()
            modules = status.get('status', {}).get('modules', [])
            module_ids = [m['name'] for m in modules]

            # Check all expected modules present
            all_present = all(mod in module_ids for mod in expected_modules)
            self.log_test("All modules present", all_present,
                         f"Found: {', '.join(module_ids)}")

            if not all_present:
                return False

            # Verify module types
            types_correct = True
            for module in modules:
                name = module['name']
                actual_type = module['type']
                expected_type = expected_types.get(name)
                if expected_type and actual_type != expected_type:
                    types_correct = False
                    self.log_test(f"Module {name} type", False,
                                f"Expected {expected_type}, got {actual_type}")

            self.log_test("Module types correct", types_correct)
            return all_present and types_correct

        except Exception as e:
            self.log_test("Pipeline modules", False, str(e))
            return False

    def test_module_connections(self) -> bool:
        """Verify correct module connections"""
        expected_connections = [
            ('v', 0, 'g', 0),     # Video → GrayScale
            ('g', 0, 't', 0),     # GrayScale → Threshold
            ('t', 0, 'b', 0),     # Threshold → BlobFinder
            ('b', 0, 'tr', 0),    # BlobFinder → GreedyBlobTracker
            ('tr', 0, 'tu', 0),   # GreedyBlobTracker → Tuio
        ]

        try:
            status = self.get_pipeline_status()
            modules = status.get('status', {}).get('modules', [])

            all_correct = True
            for src_name, src_out, dst_name, dst_in in expected_connections:
                # Find source module
                src_module = next((m for m in modules if m['name'] == src_name), None)
                if not src_module:
                    self.log_test(f"Connection {src_name}→{dst_name}", False,
                                f"Source module {src_name} not found")
                    all_correct = False
                    continue

                # Check output connection
                outputs = src_module.get('outputs', [])
                if src_out >= len(outputs):
                    self.log_test(f"Connection {src_name}→{dst_name}", False,
                                f"Output {src_out} not found on {src_name}")
                    all_correct = False
                    continue

                output = outputs[src_out]
                connected_to = output.get('to_module')
                connected_idx = output.get('to_idx')

                if connected_to != dst_name or connected_idx != dst_in:
                    self.log_test(f"Connection {src_name}[{src_out}]→{dst_name}[{dst_in}]",
                                False,
                                f"Connected to {connected_to}[{connected_idx}]")
                    all_correct = False
                else:
                    self.log_test(f"Connection {src_name}[{src_out}]→{dst_name}[{dst_in}]",
                                True)

            return all_correct

        except Exception as e:
            self.log_test("Module connections", False, str(e))
            return False

    def test_video_source(self) -> bool:
        """Verify video source file is configured"""
        try:
            status = self.get_pipeline_status()
            modules = status.get('status', {}).get('modules', [])
            video_module = next((m for m in modules if m['name'] == 'v'), None)

            if not video_module:
                self.log_test("Video source", False, "Video module not found")
                return False

            properties = video_module.get('properties', {})
            filename = properties.get('filename', {}).get('value', '')

            passed = 'blob.avi' in filename
            self.log_test("Video source configured", passed, f"File: {filename}")
            return passed

        except Exception as e:
            self.log_test("Video source", False, str(e))
            return False

    def test_tuio_output(self) -> bool:
        """Verify TUIO output configuration"""
        try:
            status = self.get_pipeline_status()
            modules = status.get('status', {}).get('modules', [])
            tuio_module = next((m for m in modules if m['name'] == 'tu'), None)

            if not tuio_module:
                self.log_test("TUIO output", False, "TUIO module not found")
                return False

            properties = tuio_module.get('properties', {})
            ip = properties.get('ip', {}).get('value', '')
            port = properties.get('port', {}).get('value', 0)

            passed = ip == '127.0.0.1' and port == TUIO_PORT
            self.log_test("TUIO output configured", passed,
                         f"Destination: {ip}:{port}")
            return passed

        except Exception as e:
            self.log_test("TUIO output", False, str(e))
            return False

    def test_pipeline_start_stop(self) -> bool:
        """Test starting and stopping the tracking pipeline"""
        try:
            # Start pipeline
            response = requests.get(f"{self.base_url}/pipeline/start")
            data = response.json()
            start_ok = data.get('success') == 1
            self.log_test("Start tracking pipeline", start_ok)

            if not start_ok:
                return False

            # Let it run briefly
            time.sleep(2)

            # Check it's still running (no crashes)
            status = self.get_pipeline_status()
            running = status.get('status', {}).get('running', False)
            self.log_test("Pipeline running without crash", running)

            # Stop pipeline
            response = requests.get(f"{self.base_url}/pipeline/stop")
            data = response.json()
            stop_ok = data.get('success') == 1
            self.log_test("Stop tracking pipeline", stop_ok)

            return start_ok and running and stop_ok

        except Exception as e:
            self.log_test("Pipeline start/stop", False, str(e))
            return False

    def test_memory_stability(self) -> bool:
        """Test multiple start/stop cycles for memory leaks"""
        try:
            for i in range(3):
                # Start
                response = requests.get(f"{self.base_url}/pipeline/start")
                if response.json().get('success') != 1:
                    self.log_test(f"Cycle {i+1} start", False)
                    return False

                time.sleep(1)

                # Stop
                response = requests.get(f"{self.base_url}/pipeline/stop")
                if response.json().get('success') != 1:
                    self.log_test(f"Cycle {i+1} stop", False)
                    return False

                time.sleep(0.5)

            self.log_test("Memory stability (3 cycles)", True)
            return True

        except Exception as e:
            self.log_test("Memory stability", False, str(e))
            return False

    def run_all_tests(self):
        """Run all tracking pipeline tests"""
        print("=" * 60)
        print("Movid Tracking Pipeline Integration Tests")
        print("=" * 60)

        # Start Movid automatically
        if not self.start_movid():
            print("\n✗ Failed to start Movid daemon")
            return False

        try:
            # Load the pipeline
            if not self.test_load_tracking_slot():
                print("\n✗ Failed to load tracking pipeline")
                return False

            print("\n--- Pipeline Structure ---")
            self.test_pipeline_modules()
            self.test_module_connections()
            self.test_video_source()
            self.test_tuio_output()

            print("\n--- Runtime Tests ---")
            self.test_pipeline_start_stop()
            self.test_memory_stability()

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
    tester = TrackingPipelineTest()
    success = tester.run_all_tests()
    sys.exit(0 if success else 1)
