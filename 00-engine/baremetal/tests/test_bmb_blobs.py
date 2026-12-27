#!/usr/bin/env python3
"""Check the GB202 bindata extractor against known trees.

  test_bmb_blobs.py OGKM_610 [--ogkm620 OGKM_620] [--ogkm570 OGKM_570]
                    [--ucodes PATH]

610: every pinned array matches its size and sha256, and the GspRmBoot
descriptor decodes to the offsets BM-B writes into GspFwWprMeta.
620 (NvU64 arrays): same sizes and descriptor offsets, descriptor version 7
(96 bytes), FMC public key identical to 610's. With --ucodes, also check the
620 UCODES.BIN (ucodes_ga10x.bin) pin.
570 (unaligned NvU8 arrays): every pinned array matches.
"""
import argparse
import hashlib
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).parent))
import bmb_blobs as B


def pinned(tree, fw):
    sources = {B.FMC: B.bindata(tree, B.FMC), B.BOOT: B.bindata(tree, B.BOOT)}
    for name, source, size, digest in B.PINS[fw]["files"]:
        if source in ("elf", "ucodes"):
            continue
        data = sources[source[0]][source[1]][0]
        assert len(data) == size, (fw, name, len(data), size)
        assert hashlib.sha256(data).hexdigest() == digest, (fw, name)
        print(f"{fw} {name:12} {size:7} B sha256 ok")
    return sources


def desc(data):
    # RM_RISCV_UCODE_DESC: version@0, appVersion@28, manifestOffset@32,
    # monitorDataOffset@40, monitorCodeOffset@48 (Clang oracle, 570/610/620).
    u = struct.unpack_from("<14I", data)
    return {"version": u[0], "appVersion": u[7], "manifestOffset": u[8],
            "monitorDataOffset": u[10], "monitorCodeOffset": u[12]}


def main(args):
    s610 = pinned(args.ogkm610, "610")
    d610 = desc(s610[B.BOOT]["UCODE_DESC_PROD"][0])
    assert d610 == {"version": 6, "appVersion": 0, "manifestOffset": 0,
                    "monitorDataOffset": 2560, "monitorCodeOffset": 61952}, d610
    print("610 desc", d610)
    if args.ogkm620:
        s620 = pinned(args.ogkm620, "620")
        fmc = B.bindata(args.ogkm620, B.FMC)
        boot = B.bindata(args.ogkm620, B.BOOT)
        assert {v[1] for v in fmc.values()} | {v[1] for v in boot.values()} == {"NvU64"}
        assert len(fmc["UCODE_IMAGE"][0]) == 287304 and len(boot["UCODE_IMAGE_PROD"][0]) == 290816
        assert fmc["UCODE_PKEY"][0] == s610[B.FMC]["UCODE_PKEY"][0]
        raw = boot["UCODE_DESC_PROD"][0]
        d620 = desc(raw)
        assert len(raw) == 96 and d620 == dict(d610, version=7), d620
        assert s620[B.BOOT]["UCODE_DESC_PROD"][0] == raw
        print("620 NvU64 arrays, pins, pkey and desc offsets ok", d620)
    if args.ucodes:
        _, source, size, digest = next(f for f in B.PINS["620"]["files"] if f[1] == "ucodes")
        got = B.check("UCODES.BIN", args.ucodes, size, digest)
        print(f"620 UCODES.BIN {got[0]} B sha256 ok")
    if args.ogkm570:
        s570 = pinned(args.ogkm570, "570")
        print("570 desc", desc(s570[B.BOOT]["UCODE_DESC_PROD"][0]))
    print("PASS")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("ogkm610")
    ap.add_argument("--ogkm620")
    ap.add_argument("--ogkm570")
    ap.add_argument("--ucodes")
    main(ap.parse_args())
