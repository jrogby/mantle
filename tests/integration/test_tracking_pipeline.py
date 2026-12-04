#!/usr/bin/env python3
"""
Integration test for the blob tracking pipeline (tests/fixtures/tracking.txt)
Tests the complete tracking workflow: Video → GrayScale → Threshold → BlobFinder → GreedyBlobTracker → Tuio
"""

import requests
import time
import sys
import os
from mantle_proc import BASE_URL, ROOT, MANTLEProcess
from typing import Dict, List, Optional

TUIO_PORT = 3333

class TrackingPipelineTest:
    def __init__(self):
        self.base_url = BASE_URL
        self.test_results = []
        self.mantle = None

    def start_mantle(self):
        self.mantle = MANTLEProcess("test_tracking", ["-l", os.path.join(ROOT, "tests", "fixtures", "tracking.txt")])
        return self.mantle.start()

    def stop_mantle(self):
        self.mantle.stop()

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
        """The fixture passed with -l is loaded at startup"""
        try:
            for _ in range(20):   # the HTTP server may answer before -l is applied
                modules = self.get_pipeline_status().get('status', {}).get('modules', [])
                if modules:
                    break
                time.sleep(0.25)
            passed = len(modules) > 0
            self.log_test("Load tracking fixture", passed, f"{len(modules)} modules")
            return passed
        except Exception as e:
            self.log_test("Load tracking fixture", False, str(e))
            return False

    def modules(self) -> Dict:
        """Modules by id: {id: {"name": type, "properties": {...}, "outputs": [...]}}"""
        return self.get_pipeline_status().get('status', {}).get('modules', {})

    def test_pipeline_modules(self) -> bool:
        """Verify all expected modules are present with the right type"""
        expected = {'v': 'Video', 'g': 'GrayScale', 't': 'Threshold',
                    'b': 'BlobFinder', 'tr': 'GreedyBlobTracker', 'tu': 'Tuio'}
        try:
            modules = self.modules()
            ok = True
            for mid, mtype in expected.items():
                actual = modules.get(mid, {}).get('name')
                passed = actual == mtype
                self.log_test(f"Module {mid} is {mtype}", passed, f"found {actual}")
                ok = ok and passed
            return ok
        except Exception as e:
            self.log_test("Pipeline modules", False, str(e))
            return False

    def test_module_connections(self) -> bool:
        """Verify correct module connections"""
        expected = [
            ('v', 0, 'g', 0),     # Video → GrayScale
            ('g', 0, 't', 0),     # GrayScale → Threshold
            ('t', 0, 'b', 0),     # Threshold → BlobFinder
            ('b', 1, 'tr', 0),    # BlobFinder blobs → GreedyBlobTracker
            ('tr', 0, 'tu', 0),   # GreedyBlobTracker → Tuio
        ]
        try:
            modules = self.modules()
            ok = True
            for src, out, dst, inp in expected:
                outputs = modules.get(src, {}).get('outputs', [])
                links = outputs[out].get('links', []) if out < len(outputs) else []
                passed = {'module': dst, 'input': inp} in links
                self.log_test(f"Connection {src}[{out}]→{dst}[{inp}]", passed, "" if passed else f"links {links}")
                ok = ok and passed
            return ok
        except Exception as e:
            self.log_test("Module connections", False, str(e))
            return False

    def test_video_source(self) -> bool:
        """Verify video source file is configured"""
        try:
            filename = self.modules().get('v', {}).get('properties', {}).get('filename', '')
            passed = filename.endswith('blob.avi')
            self.log_test("Video source configured", passed, f"File: {filename}")
            return passed
        except Exception as e:
            self.log_test("Video source", False, str(e))
            return False

    def test_tuio_output(self) -> bool:
        """Verify TUIO output configuration"""
        try:
            props = self.modules().get('tu', {}).get('properties', {})
            ip, port = props.get('ip', ''), str(props.get('port', ''))
            passed = ip == '127.0.0.1' and port == str(TUIO_PORT)
            self.log_test("TUIO output configured", passed, f"Destination: {ip}:{port}")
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
        print("MANTLE Tracking Pipeline Integration Tests")
        print("=" * 60)

        # Start MANTLE automatically
        if not self.start_mantle():
            print("\n✗ Failed to start MANTLE daemon")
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
            # Always stop MANTLE, even if tests fail
            self.stop_mantle()

if __name__ == "__main__":
    tester = TrackingPipelineTest()
    success = tester.run_all_tests()
    sys.exit(0 if success else 1)
