#!/usr/bin/env python3
"""
Integration tests for MANTLE API endpoints
"""

import requests
import json
import time
import sys
import os
from mantle_proc import BASE_URL, ROOT, MANTLEProcess
from typing import Dict, List, Optional


class MANTLEAPITest:
    def __init__(self, base_url: str = BASE_URL):
        self.base_url = base_url
        self.test_results = []
        self.mantle = None

    def start_mantle(self):
        self.mantle = MANTLEProcess("test_api", [])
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

    def test_server_running(self) -> bool:
        """Test if MANTLE server is responding"""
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
                params={'objectname': module_id, 'name': prop, 'value': value}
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

    def transport(self, **params):
        return requests.get(f"{self.base_url}/pipeline/transport", params=params, timeout=5).json()

    def wait_frame(self, vid: str, n: int, timeout: float = 5.0) -> int:
        """Shown frame of a Video module once it is n (or the last seen)"""
        end = time.time() + timeout
        frame = -1
        while time.time() < end:
            for v in self.transport().get("videos", []):
                if v["id"] == vid:
                    frame = v["frame"]
            if frame == n:
                break
            time.sleep(0.05)
        return frame

    def test_transport(self) -> bool:
        """Seek, step and in/out points of a video file (frame exact)"""
        print("\n=== Testing Transport ===")
        vid = self.test_create_module("Video")
        img = self.test_create_module("Image")
        if not vid or not img:
            return False
        ok = self.test_set_property(vid, "filename", "media/blob.avi")
        ok = ok and self.test_set_property(img, "filename", "media/fidtest1.jpg")
        ok = ok and self.test_start_pipeline()
        requests.get(f"{self.base_url}/pipeline/pause?state=on", timeout=5)
        try:
            end = time.time() + 5
            while True:
                v = next(x for x in self.transport().get("videos", []) if x["id"] == vid)
                if v["open"] and v["frames"] > 0 or time.time() > end:
                    break
                time.sleep(0.1)
            self.log_test("Transport lists the video", v["open"] == 1 and v["frames"] > 100, f"{v['frames']} frames at {v['fps']} fps")

            self.transport(objectname=vid, cmd="seek", frame=50)
            f = self.wait_frame(vid, 50)
            self.log_test("Transport seek", f == 50, f"frame {f}")
            self.transport(objectname=vid, cmd="step", delta=1)
            f = self.wait_frame(vid, 51)
            self.log_test("Transport step forward", f == 51, f"frame {f}")
            self.transport(objectname=vid, cmd="step", delta=-3)
            f = self.wait_frame(vid, 48)
            self.log_test("Transport step back", f == 48, f"frame {f}")

            self.transport(objectname=vid, cmd="in")
            self.transport(objectname=vid, cmd="out", frame=60)
            v = next(x for x in self.transport()["videos"] if x["id"] == vid)
            self.log_test("Transport in/out points", (v["in"], v["out"]) == (48, 60), f"in {v['in']} out {v['out']}")
            self.transport(objectname=vid, cmd="clear")

            res = self.transport(objectname=img, cmd="seek", frame=5)
            self.log_test("Transport refuses non-video modules", res.get("success") == 0, res.get("message", ""))
        except Exception as e:
            self.log_test("Transport", False, str(e))
            ok = False
        requests.get(f"{self.base_url}/pipeline/pause?state=off", timeout=5)
        self.test_stop_pipeline()
        self.test_remove_module(img)
        self.test_remove_module(vid)
        return ok

    def run_all_tests(self):
        """Run all API tests"""
        print("=" * 60)
        print("MANTLE API Integration Tests")
        print("=" * 60)

        # Start MANTLE automatically
        if not self.start_mantle():
            print("\n✗ Failed to start MANTLE daemon")
            return False

        try:
            # Verify server is responding
            if not self.test_server_running():
                print("\n✗ Server not responding")
                return False

            self.test_factory_list()
            self.test_pipeline_status()
            self.test_simple_pipeline()
            self.test_transport()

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
    tester = MANTLEAPITest()
    success = tester.run_all_tests()
    sys.exit(0 if success else 1)
