# SPDX-License-Identifier: GPL-2.0-or-later
"""Two independent mdoor workers share a DOS game and separate drops."""
from contextlib import contextmanager
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

EXE = Path(sys.argv[1]).resolve()


def expect(peer, data):
    received = bytearray()
    while len(received) < len(data):
        chunk = peer.recv(len(data) - len(received))
        if not chunk:
            break
        received.extend(chunk)
    if received != data:
        raise AssertionError(f"expected {data!r}, got {received!r}")


@contextmanager
def connect(root, batch, name, number):
    node = root / name
    node.mkdir()
    drop = node / "DOOR.SYS"
    drop.write_bytes(name.encode() + b"\r\n")
    (node / f"NODE{number}.DAT").touch()
    subprocess.run([EXE, "--no-window", "--listen", drop, batch, number],
                   check=True, timeout=20)
    marker = node / "MDOOR.PORT"
    port = int(marker.read_text())
    marker.unlink()
    drop.unlink()
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=10) as peer:
            expect(peer, b"\xff\xfd\x00\xff\xfb\x00")
            expect(peer, name.encode())
            yield peer
    finally:
        wait_for_exit(node)


def wait_for_exit(node):
    deadline = time.monotonic() + 10
    while list(node.glob("mdoor-*")):
        if time.monotonic() > deadline:
            raise AssertionError(f"worker for {node} failed to exit")
        time.sleep(0.02)


def finish(peer):
    peer.sendall(b"G")
    expect(peer, b"!")
    if peer.recv(1):
        raise AssertionError("unexpected data after guest exit")


def exercise(root, hangup):
    game = root / "shared game"
    game.mkdir()
    shutil.copyfile(Path(__file__).with_name("sharing.com"), game / "SHARING.COM")
    data = game / "GAME.DAT"
    data.write_bytes(b"-")
    batch = game / "GO.BAT"
    batch.write_bytes(b"@echo off\r\nSET NODE=%1\r\n"
                      b"IF EXIST D:\\NODE%NODE%.DAT SHARING.COM\r\n")
    with connect(root, batch, "A", "12") as first, connect(root, batch, "B", "23") as second:
        if hangup:
            first.close()
            wait_for_exit(root / "A")
        else:
            finish(first)
        if data.read_bytes() != b"A":
            raise AssertionError("first guest's update missing")
        if (game / "TURN.DAT").read_bytes() != b"A":
            raise AssertionError("denied create or replacement changed TURN.DAT")
        finish(second)
    if data.read_bytes() != b"B":
        raise AssertionError("second guest's update missing")
    if (game / "TURN.DAT").exists() or (game / "DONE.DAT").exists():
        raise AssertionError("second guest failed to rename and delete TURN.DAT")


for disconnect in (False, True):
    with tempfile.TemporaryDirectory(prefix="mdoor-sharing-") as tmp:
        exercise(Path(tmp), disconnect)
