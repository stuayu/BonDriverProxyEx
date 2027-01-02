#!/usr/bin/env python3
"""End-to-end test: start BonDriverProxyEx on a free 127.0.0.1 port, run test_proxy
against it, and always stop the server (by PID) afterwards, also on failure/timeout."""
import os
import shutil
import signal
import socket
import subprocess
import sys
import time
from pathlib import Path

here = Path(__file__).resolve().parent   # linux/test
root = here.parent                       # linux/

SERVER_START_TIMEOUT = 10   # seconds for the server to accept connections
SERVER_STOP_TIMEOUT = 5     # seconds after SIGTERM before SIGKILL
CLIENT_TIMEOUT = 90         # seconds for test_proxy as a whole


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def select_group(port, name):
    """True if the server on this port accepts SelectBonDriver for the group."""
    body = name.encode() + b"\0"
    with socket.create_connection(("127.0.0.1", port), timeout=5) as s:
        s.sendall(bytes([0xff, 0, 0, 0]) + len(body).to_bytes(4, "big") + body)
        reply = b""
        while len(reply) < 9:
            data = s.recv(9 - len(reply))
            if not data:
                return False
            reply += data
    return reply[8] == 1


def request(s, command, body=b""):
    """Send one command and return the payload of its reply."""
    s.sendall(bytes([0xff, command, 0, 0]) + len(body).to_bytes(4, "big") + body)

    def need(n):
        data = b""
        while len(data) < n:
            part = s.recv(n - len(data))
            if not part:
                raise ConnectionError("closed")
            data += part
        return data

    head = need(8)
    return need(int.from_bytes(head[4:8], "big"))


def create(port, group):
    """SelectBonDriver + CreateBonDriver; returns (created, seconds)."""
    start = time.monotonic()
    with socket.create_connection(("127.0.0.1", port), timeout=30) as s:
        ok = request(s, 0, group.encode() + b"\0")[0] == 1
        if ok:
            try:
                ok = request(s, 1)[0] == 1
            except ConnectionError:     # the server closes after a failed CreateBonDriver
                ok = False
    return ok, time.monotonic() - start


def check_create_timeout(port):
    """A driver that does not return must not stop the other groups."""
    ok, first = create(port, "Silent")
    if ok or not 1.5 <= first <= 4:
        return "first attempt: created=%s after %.1fs" % (ok, first)
    ok, again = create(port, "Silent")
    if ok or again > 1:
        return "second attempt: created=%s after %.1fs" % (ok, again)
    ok, other = create(port, "Dummy")
    if not ok or other > 1:
        return "other group: created=%s after %.1fs" % (ok, other)
    time.sleep(6)       # the abandoned call has returned by now
    ok, later = create(port, "Silent")
    if ok or not 1.5 <= later <= 4:
        return "after return: created=%s after %.1fs" % (ok, later)
    time.sleep(6)
    return None


def write_ini(port, extra):
    (root / "BonDriverProxyEx.ini").write_text(
        "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d, %d\nB25=0\nB61=0\nCREATE_TIMEOUT=2\n"
        "[BONDRIVER]\n00=Dummy;DummyBonDriver.so\n01=Silent;DummyH.so\nDIR_PATH=\n[SYSTEM]\n" % (port, extra))
    (root / "BonDriver_Proxy.ini").write_text(
        "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nBONDRIVER=Dummy\nB25=0\nB61=0\n" % port)


def wait_listening(srv, port):
    deadline = time.monotonic() + SERVER_START_TIMEOUT
    while time.monotonic() < deadline:
        if srv.poll() is not None:
            return "server exited early (code %s)" % srv.returncode
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.5):
                return None
        except OSError:
            time.sleep(0.1)
    return "server did not start listening within %ds" % SERVER_START_TIMEOUT


def kill_group(proc):
    """SIGKILL the child's process group (it was started with its own session)."""
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except OSError:
        pass


def stop_server(srv):
    if srv.poll() is None:
        srv.send_signal(signal.SIGTERM)
        try:
            srv.wait(timeout=SERVER_STOP_TIMEOUT)
        except subprocess.TimeoutExpired:
            srv.kill()
            srv.wait(timeout=SERVER_STOP_TIMEOUT)


def main():
    port = free_port()
    print("using port %d" % port, flush=True)
    extra = free_port()
    write_ini(port, extra)
    # Copy the freshly built dummy driver next to the server (LoadLibrary search dir).
    shutil.copy(here / "DummyBonDriver.so", root / "DummyBonDriver.so")
    shutil.copy(here / "DummyBonDriver.so", root / "DummyH.so")

    srv = subprocess.Popen([str(root / "BonDriverProxyEx")], cwd=str(root),
                           stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True)
    try:
        err = wait_listening(srv, port)
        if err:
            print("FAIL:", err, flush=True)
            return 1
        print("server listening on %d pid %d" % (port, srv.pid), flush=True)
        err = wait_listening(srv, extra)
        if err or not select_group(extra, "Dummy"):
            print("FAIL: second port %d: %s" % (extra, err or "group not selectable"), flush=True)
            return 1
        print("second port %d ok" % extra, flush=True)
        err = check_create_timeout(port)
        if err:
            print("FAIL: CREATE_TIMEOUT:", err, flush=True)
            return 1
        print("create timeout ok", flush=True)
        # Own process group, so a timeout also stops anything test_proxy started.
        cli = subprocess.Popen([str(here / "test_proxy")], cwd=str(root),
                               stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, start_new_session=True)
        try:
            out, err = cli.communicate(timeout=CLIENT_TIMEOUT)
        except subprocess.TimeoutExpired:
            kill_group(cli)
            out, err = cli.communicate()
            print(out, end="")
            print(err, end="")
            print("FAIL: test_proxy timed out after %ds" % CLIENT_TIMEOUT, flush=True)
            return 1
        finally:
            kill_group(cli)
        print(out, end="")
        if err:
            print(err, end="")
        if cli.returncode != 0:
            print("FAIL: test_proxy exit %d" % cli.returncode, flush=True)
            return 1
        print("PASS", flush=True)
        return 0
    finally:
        stop_server(srv)
        out = srv.stdout.read() if srv.stdout else ""
        if out.strip():
            print("server output:\n" + out, end="", flush=True)


if __name__ == "__main__":
    sys.exit(main())
