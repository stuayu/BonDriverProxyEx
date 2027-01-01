#!/usr/bin/env python3
"""Bonded carriers ([BOND]): three dummy tuners receive one extended TSMF stream,
the server combines it into TLV."""
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

from run_test import free_port, wait_listening, stop_server

here = Path(__file__).resolve().parent
root = here.parent
work = here / "bond_work"


def main():
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir()
    port = free_port()
    shutil.copy(root / "BonDriverProxyEx", work / "BonDriverProxyEx")
    for name in ("DummyC1.so", "DummyC2.so", "DummyC3.so"):
        shutil.copy(here / "DummyBonDriver.so", work / name)
    (work / "BonDriverProxyEx.ini").write_text(
        "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nB25=0\nB61=0\n"
        "[BONDRIVER]\n00=CAS;DummyC1.so;DummyC2.so;DummyC3.so\nDIR_PATH=\n[SYSTEM]\n"
        "[BOND]\nBS8K=CAS;C1,C2,0/2\n" % port)
    for client, name in (("A", "BS8K"), ("B", "BS8K"), ("C", "CAS"), ("D", "CAS")):
        shutil.copy(root / "BonDriver_Proxy.so", work / ("Client%s.so" % client))
        (work / ("Client%s.ini" % client)).write_text(
            "[OPTION]\nADDRESS=127.0.0.1\nPORT=%d\nBONDRIVER=%s\nB25=1\nB61=0\nCHANNEL_LOCK=0\n" % (port, name))

    srv = subprocess.Popen(shlex.split(os.environ.get("SERVER_WRAPPER", "")) + [str(work / "BonDriverProxyEx")], cwd=str(work),
                           stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True)
    ok = False
    try:
        err = wait_listening(srv, port)   # SERVER_WRAPPER="valgrind ..." to check memory
        if err:
            print("FAIL:", err)
            return 1
        try:
            cli = subprocess.run([str(here / "test_bond")], cwd=str(work), timeout=150,
                                 stdin=subprocess.DEVNULL, capture_output=True, text=True)
        except subprocess.TimeoutExpired as e:
            out = e.stdout or ""
            print(out if isinstance(out, str) else out.decode(errors="replace"))
            print("FAIL: test_bond timed out")
            return 1
        print(cli.stdout + cli.stderr, end="")
        ok = cli.returncode == 0 and srv.poll() is None
        print("PASS" if ok else "FAIL: exit %s, server %s" % (cli.returncode, srv.poll()))
        return 0 if ok else 1
    finally:
        stop_server(srv)
        log = work / "BonDriverProxyEx.ini.route.log"
        if not ok and log.exists():
            print(log.read_text(errors="replace"))
            print(srv.stdout.read())


if __name__ == "__main__":
    sys.exit(main())
