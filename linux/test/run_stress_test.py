#!/usr/bin/env python3
"""Load test of the server (built with AddressSanitizer when available as
BonDriverProxyEx.asan). usage: run_stress_test.py [iterations] [seeds]"""
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

from run_test import free_port, wait_listening, stop_server

here = Path(__file__).resolve().parent
root = here.parent
work = here / "route_work"


def run(seed, iterations):
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    port = free_port()
    server = root / "BonDriverProxyEx.asan"
    if not server.exists():
        server = root / "BonDriverProxyEx"
    shutil.copy(server, work / "BonDriverProxyEx")
    for name in ("DummyT1.so", "DummyM1.so"):
        shutil.copy(here / "DummyBonDriver.so", work / name)
    (work / "BonDriverProxyEx.ini").write_text(
        "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nB25=0\nB61=0\nGROUP_LOCK=%s\n"
        "[BONDRIVER]\n00=Multi;DummyM1.so\n01=Terra;DummyT1.so\nDIR_PATH=\n[SYSTEM]\n"
        "[PUBLISH]\nALL=GR,BS,CS ; comment\nTERR=GR\n" % (port, os.environ.get("GROUP_LOCK", "0")))
    if os.environ.get("NO_PUBLISH"):
        ini = work / "BonDriverProxyEx.ini"
        ini.write_text(ini.read_text().split("[PUBLISH]")[0])
    # client, name, channel lock
    names = (("ALL", 0), ("ALL", 0), ("TERR", 0), ("TERR", 255), ("Multi", 0), ("Terra", 1))
    if os.environ.get("NO_PUBLISH"):
        names = (("Multi", 0), ("Multi", 0), ("Terra", 0), ("Terra", 255), ("Multi", 0), ("Terra", 1))
    for i, (name, lock) in enumerate(names):
        shutil.copy(root / "BonDriver_Proxy.so", work / ("Client%d.so" % i))
        (work / ("Client%d.ini" % i)).write_text(
            "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nBONDRIVER=%s\nB25=0\nB61=0\nCHANNEL_LOCK=%d\n" % (port, name, lock))
    log = open(work / "server.log", "w")
    # e.g. SERVER_WRAPPER="valgrind --log-file=valgrind.log --leak-check=no"
    wrapper = os.environ.get("SERVER_WRAPPER", "").split()
    srv = subprocess.Popen(wrapper + [str(work / "BonDriverProxyEx")], cwd=str(work),
                           stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
    ok = False
    try:
        err = wait_listening(srv, port)
        if err:
            print("FAIL:", err)
            return False
        try:
            cli = subprocess.run([str(here / "test_stress"), str(iterations), str(seed)], cwd=str(work),
                                 timeout=240, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                 errors="replace")
            print(cli.stdout + cli.stderr[-2000:], end="")
            ok = cli.returncode == 0 and srv.poll() is None
            if not ok:
                print("FAIL: client exit %s, server %s" % (cli.returncode, srv.poll()))
        except subprocess.TimeoutExpired:
            print("FAIL: test_stress timed out (seed %d)" % seed)
        if ok and not wrapper:
            # every connection is closed: no thread or socket may be left behind
            time.sleep(2)
            threads = len(os.listdir("/proc/%d/task" % srv.pid))
            fds = len(os.listdir("/proc/%d/fd" % srv.pid))
            print("server after the load: %d threads, %d open files" % (threads, fds))
            if threads > 2 or fds > 8:
                print("FAIL: threads or sockets were left behind")
                ok = False
        return ok
    finally:
        stop_server(srv)
        log.close()
        text = (work / "server.log").read_text(errors="replace")
        if "ERROR: AddressSanitizer" in text:
            ok = False
            print(text[:6000])
            print("FAIL: AddressSanitizer")
        vg = work / "valgrind.log"
        if vg.exists():
            report = vg.read_text(errors="replace")
            summary = [line for line in report.splitlines() if "ERROR SUMMARY" in line]
            print(summary[-1] if summary else "valgrind: no summary")
            if not summary or " 0 errors" not in summary[-1]:
                print(report[:12000])


def main():
    iterations = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    seeds = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    for seed in range(1, seeds + 1):
        print("--- seed %d" % seed, flush=True)
        if not run(seed, iterations):
            return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
