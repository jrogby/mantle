"""Blob tracking end to end: video in, TUIO messages out (fixtures/tracking.txt)."""

import socket
import struct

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


def test_blobs_arrive_as_tuio(tmp_path):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        udp.bind(("127.0.0.1", 0))
        udp.settimeout(20)
        pipeline = tmp_path / "pipeline.txt"
        source = ROOT / "tests" / "fixtures" / "tracking.txt"
        pipeline.write_text(headless(source.read_text(), tmp_path, udp.getsockname()[1]))
        with Mantle("tracking", pipeline):
            frames = []
            for _ in range(20):
                messages = osc_messages(udp.recv(65536))
                assert {m[0] for m in messages} == {"/tuio/2Dcur"}
                alive = next(m[2:] for m in messages if m[1] == "alive")
                touches = {m[2]: m[3:5] for m in messages if m[1] == "set"}
                assert set(touches) == set(alive)
                assert all(0 <= v <= 1 for xy in touches.values() for v in xy)
                assert any(m[1] == "fseq" for m in messages)
                frames.append(touches)
    assert any(frames), "no blob was tracked"
    kept = sum(bool(a.keys() & b.keys()) for a, b in zip(frames, frames[1:]))
    assert kept > len(frames) // 2, "blobs do not keep their ids between frames"
