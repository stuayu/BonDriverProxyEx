#!/usr/bin/env python3
"""Publish names / type based routing: one server with a terrestrial only tuner and a
multi tuner, several clients (one BonDriver_Proxy.so copy each)."""
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

from run_test import free_port, wait_listening, stop_server

here = Path(__file__).resolve().parent
root = here.parent
work = here / "route_work"


def main(suffix=""):
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    port = free_port()
    shutil.copy(root / "BonDriverProxyEx", work / "BonDriverProxyEx")
    for name in ("DummyT1%s.so" % suffix, "DummyM1%s.so" % suffix, "DummyF1.so"):
        shutil.copy(here / "DummyBonDriver.so", work / name)
    # the multi tuner comes first in the ini: terrestrial must still prefer the dedicated one
    (work / "BonDriverProxyEx.ini").write_text(
        "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nB25=0\nB61=0\n"
        "[BONDRIVER]\n00=Multi;DummyM1%s.so\n01=Broken;DummyF1.so\n02=Terra;DummyT1%s.so\nDIR_PATH=\n[SYSTEM]\n"
        "[PUBLISH]\nALL=GR,BS,CS\nTERR=GR\nNONE=J83B\n" % (port, suffix, suffix))
    for client, name in (("A", "TERR"), ("B", "ALL"), ("C", "ALL"), ("D", "ALL"), ("E", "NONE"), ("H", "ALL"), ("I", "ALL")):
        shutil.copy(root / "BonDriver_Proxy.so", work / ("Client%s.so" % client))
        (work / ("Client%s.ini" % client)).write_text(
            "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nBONDRIVER=%s\nB25=0\nB61=0\nCHANNEL_LOCK=%d\n"
            % (port, name, 255 if client in "HI" else 0))

    srv = subprocess.Popen([str(work / "BonDriverProxyEx")], cwd=str(work),
                           stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True)
    ok = False
    try:
        err = wait_listening(srv, port)
        if err:
            print("FAIL:", err)
            return 1
        try:
            cli = subprocess.run([str(here / "test_route")], cwd=str(work), timeout=90,
                                 stdin=subprocess.DEVNULL, capture_output=True, text=True)
        except subprocess.TimeoutExpired as e:
            out = e.stdout or ""
            print(out if isinstance(out, str) else out.decode(errors="replace"))
            print("FAIL: test_route timed out")
            return 1
        print(cli.stdout + cli.stderr, end="")
        # a client which dies while receiving must not take the server down (SIGPIPE)
        for _ in range(3):
            dying = subprocess.Popen([str(here / "test_route"), "hold"], cwd=str(work),
                                     stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True)
            ready = dying.stdout.readline().strip()
            time.sleep(0.3)
            dying.send_signal(signal.SIGSTOP)   # stops reading: the server blocks inside send()
            time.sleep(1.0)
            dying.kill()
            dying.wait()
            time.sleep(0.5)
            if ready != "ready" or srv.poll() is not None:
                print("FAIL: server after a killed client: %s (client said %r)" % (srv.poll(), ready))
                return 1
        print("server survived killed clients")
        ok = cli.returncode == 0 and srv.poll() is None
        print("PASS" if ok else "FAIL: exit %s, server %s" % (cli.returncode, srv.poll()))
        return 0 if ok else 1
    finally:
        stop_server(srv)
        if not ok:
            log = work / "BonDriverProxyEx.ini.route.log"
            if log.exists():
                print(log.read_text(errors="replace"))
            print(srv.stdout.read())


if __name__ == "__main__":
    # the second run: drivers that list nothing until OpenTuner (a relay through BonDriver_Proxy)
    sys.exit(main() or main("_needopen"))
