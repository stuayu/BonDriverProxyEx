#!/usr/bin/env python3
"""GROUP_LOCK: a tuner that is slow in one call must not delay the other groups."""
import shutil
import subprocess
import sys
from pathlib import Path

from run_test import free_port, wait_listening, stop_server

here = Path(__file__).resolve().parent
root = here.parent
work = here / "lock_work"

# phase of DummyS<phase>.so, see DummyBonDriver.cpp
PHASES = {"o": "OpenTuner", "s": "SetChannel", "g": "GetSignalLevel", "c": "CloseTuner",
          "r": "Release", "e": "EnumChannelName"}


def run(phase, group_lock):
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    port = free_port()
    shutil.copy(root / "BonDriverProxyEx", work / "BonDriverProxyEx")
    slow = "DummyS%s.so" % phase
    for name in (slow, "DummyBonDriver.so"):
        shutil.copy(here / "DummyBonDriver.so", work / name)
    (work / "BonDriverProxyEx.ini").write_text(
        "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nB25=0\nB61=0\n%s"
        "[BONDRIVER]\n00=Slow;%s\n01=Fast;DummyBonDriver.so\nDIR_PATH=\n[SYSTEM]\n" % (port, "" if group_lock is None else "GROUP_LOCK=%d\n" % group_lock, slow))
    for name in ("Slow", "Fast"):
        shutil.copy(root / "BonDriver_Proxy.so", work / (name + ".so"))
        (work / (name + ".ini")).write_text(
            "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nBONDRIVER=%s\nB25=0\nB61=0\n" % (port, name))
    log = open(work / "server.log", "w")
    srv = subprocess.Popen([str(work / "BonDriverProxyEx")], cwd=str(work),
                           stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
    try:
        err = wait_listening(srv, port)
        if err:
            print("FAIL:", err)
            return False
        try:
            cli = subprocess.run([str(here / "test_lock"), "blocked" if group_lock == 0 else "free"], cwd=str(work),
                                 timeout=90, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                 errors="replace")
        except subprocess.TimeoutExpired:
            print("FAIL: test_lock timed out")
            return False
        print(cli.stdout + cli.stderr[-2000:], end="")
        return cli.returncode == 0 and srv.poll() is None
    finally:
        stop_server(srv)
        log.close()


def main():
    ok = True
    # without the option the fast group has to wait, which proves the dummy is slow
    for phase, group_lock in [("s", 0), ("c", 0), ("r", 0)] + [(p, 1) for p in PHASES] + [("s", None)]:
        print("--- slow %s, GROUP_LOCK=%s" % (PHASES[phase], "default" if group_lock is None else group_lock), flush=True)
        ok = run(phase, group_lock) and ok
    if ok:
        shutil.rmtree(work, ignore_errors=True)
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
