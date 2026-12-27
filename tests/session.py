# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the Unix door using real sockets and a DOS guest."""
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time

EXE = Path(sys.argv[1]).resolve()
OPENING = b"\xff\xfd\x00\xff\xfb\x00"
DATA = bytes(range(256))
WIRE = DATA + b"\xff"


def receive(peer, expected):
    buf = bytearray()
    while len(buf) < len(expected):
        chunk = peer.recv(len(expected) - len(buf))
        assert chunk, "unexpected end of stream"
        buf.extend(chunk)
    assert buf == expected, (buf, expected)


def direct(node, batch):
    with socket.create_server(("127.0.0.1", 0)) as server:
        caller = socket.create_connection(server.getsockname(), timeout=5)
        mystic, _ = server.accept()
    with caller, mystic:
        drop = node / "door32.sys"
        drop.write_bytes(b"2\r\n-1\r\n")
        assert subprocess.call([EXE, drop, batch]) == 125
        drop.write_bytes(f"2\r\n{mystic.fileno()}\r\n".encode())
        mystic.settimeout(5)
        probe = batch.with_name("NODE.BAT")
        probe.write_bytes(b"@echo off\r\nIF \"%1\"==\"37\" echo ok>NODE.TXT\r\n")
        for number, status in [("%N", 125), ("37", 0)]:
            assert subprocess.call([EXE, drop, probe, number], pass_fds=[mystic.fileno()]) == status
        receive(caller, OPENING)
        assert probe.with_suffix(".TXT").exists()
        for option, payload in [("--telnet", WIRE), ("--raw", DATA)]:
            cmd = [EXE, "--no-window", option, drop, batch]
            with subprocess.Popen(cmd, pass_fds=[mystic.fileno()]) as proc:
                if option == "--telnet":
                    receive(caller, OPENING)
                    caller.sendall(b"\xff\xfb\x00\xff\xfd\x00")
                caller.sendall(payload + b"M")
                receive(caller, payload)
                assert proc.wait(timeout=10) == 42
                receive(mystic, b"M")
        with subprocess.Popen([EXE, drop, batch], pass_fds=[mystic.fileno()]) as proc:
            receive(caller, OPENING)
            caller.close()
            assert proc.wait(timeout=10) == 126
        drop.unlink()


def wait_cleanup(node, seconds=5):
    end = time.monotonic() + seconds
    while list(node.glob("mdoor-*")):
        assert time.monotonic() < end, "worker failed to remove drop files"
        time.sleep(0.02)
    assert not (node / "MDOOR.PORT").exists()


def listener(node, batch):
    ready = node / "MDOOR.PORT"
    cmd = [EXE, "--listen", node / "DOOR.SYS", batch]
    assert subprocess.call([EXE, "--raw", *cmd[1:]]) == 125
    ready.write_text("1234\n")
    assert subprocess.call(cmd) == 125
    assert ready.read_text() == "1234\n"
    ready.unlink()
    for mode in ("timeout", "hangup", "game"):
        # DD runs the launcher in /bin/sh and waits for the shell to exit.
        # A worker retaining the shell's pipes would hang communicate().
        subprocess.run(["/bin/sh", "-c", '"$@"', "sh", *cmd],
                       check=True, timeout=5, capture_output=True)
        port = int(ready.read_text())
        if mode == "timeout":
            wait_cleanup(node, 20)
            continue
        ready.unlink()
        for name in ("DOOR.SYS", "OTHER.TXT"):
            (node / name).unlink()
        with socket.create_connection(("127.0.0.1", port), timeout=5) as peer:
            receive(peer, OPENING)
            drops(node)
            assert not ready.exists()
            if mode == "game":
                peer.sendall(WIRE)
                receive(peer, WIRE)
                assert peer.recv(1) == b""
        wait_cleanup(node)


def drops(node):
    (node / "DOOR.SYS").write_bytes(b"caller\r\n")
    (node / "OTHER.TXT").write_bytes(b"extra drop file\r\n")


with tempfile.TemporaryDirectory(prefix="mdoor-session-") as tmp:
    game = Path(tmp) / "game files"
    node = Path(tmp) / "node files"
    game.mkdir()
    node.mkdir()
    shutil.copyfile(Path(__file__).with_name("echo.com"), game / "ECHO256.COM")
    batch = game / "GO.BAT"
    batch.write_bytes(b"@echo off\r\nif exist D:\\DOOR.SYS ECHO256.COM\r\n")
    drops(node)
    direct(node, batch)
    listener(node, batch)
