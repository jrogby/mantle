"""Blob tracking end to end: video in, TUIO messages out (fixtures/tracking.txt)."""

import socket
import struct

import pytest
from mantle import ROOT, Mantle, headless


def osc_messages(packet: bytes) -> list[list]:
    """Messages of an OSC bundle as [address, arg, ...] (types i, f, s)."""
    assert packet.startswith(b"#bundle\0")
    messages, pos = [], 16
    while pos < len(packet):
        size = struct.unpack_from(">i", packet, pos)[0]
        msg, pos = packet[pos + 4:pos + 4 + size], pos + 4 + size
        at = 0

        def string():
            nonlocal at
            end = msg.index(b"\0", at)
            text = msg[at:end].decode()
            at = (end + 4) & ~3
            return text

        args = [string()]
        for kind in string()[1:]:
            if kind == "s":
                args.append(string())
            else:
                args.append(struct.unpack_from(">" + kind, msg, at)[0])
                at += 4
        messages.append(args)
    return messages


def track(tmp_path, edit=lambda text: text) -> list[dict]:
    """Runs fixtures/tracking.txt; returns {id: [x, y]} for each of 20 TUIO bundles."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        udp.bind(("127.0.0.1", 0))
        udp.settimeout(20)
        pipeline = tmp_path / "pipeline.txt"
        source = edit((ROOT / "tests" / "fixtures" / "tracking.txt").read_text())
        pipeline.write_text(headless(source, tmp_path, udp.getsockname()[1]))
        with Mantle("tracking", pipeline):
            frames = []
            for _ in range(20):
                messages = osc_messages(udp.recv(65536))
                assert {m[0] for m in messages} == {"/tuio/2Dcur"}
                alive = next(m[2:] for m in messages if m[1] == "alive")
                touches = {m[2]: m[3:5] for m in messages if m[1] == "set"}
                assert set(touches) == set(alive)
                assert any(m[1] == "fseq" for m in messages)
                frames.append(touches)
    assert any(frames), "no blob was tracked"
    return frames


@pytest.mark.parametrize("tracker", ["BlobTrackerGreedy", "BlobTrackerMunkres", "GreedyBlobTracker"])
def test_blobs_arrive_as_tuio(tmp_path, tracker):
    """The last one is the old name of the first: saved pipelines keep working."""
    frames = track(tmp_path, lambda text: text.replace("BlobTrackerGreedy", tracker))
    assert all(0 <= v <= 1 for touches in frames for xy in touches.values() for v in xy)
    kept = sum(bool(a.keys() & b.keys()) for a, b in zip(frames, frames[1:]))
    assert kept > len(frames) // 2, "blobs do not keep their ids between frames"


def test_blob_justify(tmp_path):
    """x = 0.25 for every blob, y moved by 2."""

    def edit(text):
        return text.replace(
            "pipeline connect b 1 tr 0",
            "pipeline create BlobJustify j\npipeline set j ma 0\npipeline set j dx 0.25\npipeline set j dy 2\n"
            "pipeline connect b 1 j 0\npipeline connect j 0 tr 0",
        )

    moved = [xy for touches in track(tmp_path, edit) for xy in touches.values()]
    assert all(x == 0.25 and 2 <= y <= 3 for x, y in moved)
