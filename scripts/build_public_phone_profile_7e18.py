#!/usr/bin/env python3
"""Assemble a private 7E18 physical candidate from checked local parents."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT))
from scripts.build_pinephone_uboot_bundle import legacy_script


def sha(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def build(out, base, cpu, recovery, storage, accepted):
    work_root = (ROOT / 'work').resolve()
    paths = (out, base, cpu, recovery, storage, accepted)
    if not all(path.is_relative_to(work_root) for path in paths):
        raise ValueError('all inputs and output must be beneath ignored work/')
    if out.exists():
        raise FileExistsError(out)
    b = json.loads((base/"build-report.json").read_text())
    c = json.loads((cpu/"report.json").read_text())
    p = json.loads((cpu/"probe2/report.json").read_text())
    r = json.loads((recovery/"report.json").read_text())
    s = json.loads((storage/"report.json").read_text())
    a = json.loads((accepted/"manifest.json").read_text())
    assert b["build"] == c["build"] == r["build"] == s["build"] == "7E18"
    assert p["passed"] and p["candidate_report_sha256"] == sha(cpu/"report.json")
    assert r["ready_for_root_packaging"] and r["physical_storage_profile"] == str(storage)
    assert r["recovery_entry"] == s["recovery_entry"] == "0xc0808001"
    assert c["profile"] == r["base_profile"] == str(base)
    assert s["base_report_sha256"] == sha(base/"build-report.json")
    for name,digest in b["files"].items(): assert sha(base/name) == digest, name
    for name in ("initializer", "policy", "bootargs"):
        assert sha(cpu/(name+".bin")) == c[name+"_sha256"], name
    assert sha(recovery/"module.bin") == r["module_sha256"]
    assert sha(storage/"storage.bin") == s["storage_sha256"]
    accepted_by_name = {item["name"]:item for item in a["files"]}
    for name in ("board.dtb", "applelogo-grey.bin", "applelogo-xrgb8888.bin"):
        assert sha(accepted/name) == accepted_by_name[name]["sha256"], name
    inputs = {
        "initializer.bin": (cpu/"initializer.bin",0x40080000),
        "kernel.bin": (base/"kernel.bin",0x50000000),
        "device-tree.bin": (base/"device-tree.bin",0x507D4000),
        "bootargs.bin": (cpu/"bootargs.bin",0x507E0000),
        "module.bin": (recovery/"module.bin",0x50800000),
        "storage.bin": (storage/"storage.bin",0x50810000),
        "aes.bin": (base/"aes.bin",0x50820000),
        "policy.bin": (cpu/"policy.bin",0x50830000),
        "board.dtb": (accepted/"board.dtb",0x4FA00000),
        "applelogo-grey.bin": (accepted/"applelogo-grey.bin",0x43008000),
        "applelogo-xrgb8888.bin": (accepted/"applelogo-xrgb8888.bin",0x57F00000),
    }
    ranges = sorted((address,address+path.stat().st_size,name) for name,(path,address) in inputs.items())
    for before,after in zip(ranges,ranges[1:]): assert before[1] <= after[0], (before,after)
    assert inputs["policy.bin"][1] + inputs["policy.bin"][0].stat().st_size == 0x50840000
    for start,end,name in ranges: assert end <= 0x5A000000 or start >= 0x5C000000, name
    out.mkdir()
    files = []
    for name,(source,address) in inputs.items():
        target = out/name; shutil.copyfile(source,target)
        digest = sha(source); assert sha(target) == digest
        files.append({"name":name,"bytes":target.stat().st_size,"sha256":digest,
                      "load_address":hex(address),"source":str(source)})
    command = [
        "setenv stdout serial", "setenv stderr serial",
        "echo AppleHV isolated iPhone OS 3.1.3 first physical test",
        "gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107 || exit 1",
        'if test "${devtype}" != "mmc" || test "${devnum}" != "1" || test "${distro_bootpart}" != "3"; then echo Wrong boot device; exit 1; fi',
    ]
    for item in files:
        name = item["name"]
        command.append(
            f'if fatload ${{devtype}} ${{devnum}}:${{distro_bootpart}} {item["load_address"]} /profiles/iphone313/{name}; then '
            f'if test "${{filesize}}" != "{item["bytes"]:x}"; then echo size:{name}; exit 1; fi; '
            f'else echo load:{name}; exit 1; fi')
    receipt = int(s["bootloader_receipt_physical"],16)
    assert receipt == 0x5083E180 and s["bootloader_receipt_words"] == [0x50564841,61071360,6291456,2097152]
    for index,word in enumerate(s["bootloader_receipt_words"]):
        address = receipt + index*4
        command.append(f"mw.l {address:#x} {word:#x} 1 && itest.l *{address:#x} == {word:#x} || exit 1")
    command += ["echo AppleHV 7E18 profile loaded; data writes are RAM-only",
                "setenv bootargs", "booti 0x40080000 - 0x4fa00000"]
    text = "\n".join(command) + "\n"
    script = legacy_script(text)
    header = bytearray(script[:64]); wanted = struct.unpack_from(">I",header,4)[0]
    struct.pack_into(">I",header,4,0)
    assert zlib.crc32(header) == wanted and zlib.crc32(script[64:]) == struct.unpack_from(">I",script,24)[0]
    (out/"native.guarded.cmd").write_text(text)
    (out/"native.guarded.scr").write_bytes(script)
    files.append({"name":"native.guarded.scr","bytes":len(script),"sha256":sha(out/"native.guarded.scr"),
                  "load_address":"0x4f800000","source":"generated-original-guarded-script"})
    evidence = [base/"build-report.json",base/"run1/report.json",cpu/"report.json",cpu/"probe2/report.json",
                recovery/"report.json",storage/"report.json",accepted/"manifest.json",Path(__file__).resolve()]
    manifest = {
        "schema_version":1,"profile":"iphone313","build":"7E18","device":"iPhone1,1 guest on owner PinePhone",
        "files":files,"physical_executed":False,"selector_enabled":False,
        "boot_method":"UART U-Boot interrupt; source this profile only; AHVONCE stays D",
        "physical_blocks":61071360,"logical_first_block":6291456,"logical_block_count":2097152,
        "root_first_block_logical":2048,"root_block_count":846240,
        "root_source_sha256":"c3251e7f092c939d5818e92086cb47680981cfb03731de7b55d238c942eb5e82",
        "data_first_block_logical":849920,"data_block_count":1048576,
        "data_source_sha256":"bbb0028da0cc3eec0eb30700571d5425c4a30881cdc80fd70fd7a755237e9f2d",
        "logical_image_sha256":"6cdcddd2b5cf25d23568824fec94eefd907c47a5eeef92749e5f5f2bb9596624",
        "guest_writes_enabled":True,"physical_writes_enabled":False,"writes_volatile_only":True,
        "cow_physical":"0x5a000000","cow_bytes":33554432,"usable_guest_ram":["0x50000000","0x57400000"],
        "bootargs_version":6,"bootargs_physical":"0x507e0000","entry_physical":"0x50069040",
        "framebuffer":{"physical":"0x47c00000","stride":2880,"width":720,"height":1440,"depth":32},
        "ppmr_diagnostic_only":False,"a53_handling":"Shared verified lifecycle; explicit absent legacy peripheral port; unsupported resume guarded",
        "anx_off":"Accepted PD10=1, PD6/9/11=0 U-Boot sequence, then actual XNU mux/latch readback",
        "power_precondition":s["supply_precondition"],"pmic_register_writes":[],
        "delayed_bsd_reboot_seconds":180,"independent_watchdog_armed":False,
        "recovery_limit":r["recovery_limit"],
        "evidence_sha256":{str(path):sha(path) for path in evidence},
        "pending_before_boot":["fresh protected-copy and rollback gate","isolated window availability review/install/readback","archived rollback space and additive profile stage/readback"],
        "source_code_security_bypass_added":False,
    }
    (out/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    allocation = sum(((item["bytes"]+2047)//2048)*2048 for item in files)
    allocation += ((out.joinpath("manifest.json").stat().st_size+2047)//2048)*2048 + 4096
    report = {"profile":str(out),"manifest_sha256":sha(out/"manifest.json"),"script_sha256":sha(out/"native.guarded.scr"),
              "script_bytes":len(script),"files":len(files),"payload_bytes":sum(x["bytes"] for x in files),
              "cluster_rounded_allocation_bytes_including_manifest_and_directory_budget":allocation,
              "safety_reserve_bytes":1048576,"files_independently_verified":True,
              "ram_intervals_disjoint":True,"physical_executed":False,"no_media_access":True}
    (out/"packaging-report.json").write_text(json.dumps(report,indent=2)+"\n")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('out', 'base', 'cpu', 'recovery', 'storage', 'accepted'):
        parser.add_argument('--' + option, required=True, type=Path)
    args = parser.parse_args()
    paths = [getattr(args, name).resolve() for name in
             ('out', 'base', 'cpu', 'recovery', 'storage', 'accepted')]
    print(json.dumps(build(*paths), indent=2))
