"""Synthetic multiblob FEL upload tests; no device access."""

import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import run_pinephone_fel_kernel_upload as kernel_upload  # noqa: E402
import run_pinephone_fel_guarded_lcd_journal as guard  # noqa: E402
from check_pinephone_nuttx_lcd_image import FLAGS, TEXT_OFFSET  # noqa: E402


def sha(data):
    return hashlib.sha256(data).hexdigest()


class FakeFel:
    def __init__(self, *, corrupt_at=None, timeout_at=None, dram_mib=3072):
        self.calls = []
        self.uploads = []
        self.corrupt_at = corrupt_at
        self.timeout_at = timeout_at
        self.dram_mib = dram_mib
        self.report_path = None
        self.spl_count = 0

    def __call__(self, command, **kwargs):
        args = command[3:]
        self.calls.append((args, kwargs["timeout"]))
        if self.report_path is not None:
            report = json.loads(self.report_path.read_text())
            assert report["commands"][-1]["outcome"] == "running"
        if args == ["version"]:
            return subprocess.CompletedProcess(command, 0,
                                               "AWUSBFEX soc=00001689(A64) ok\n", "")
        if args[0] == "spl":
            self.spl_count += 1
            return subprocess.CompletedProcess(command, 0, "", "")
        if args[:3] == ["read", "0x10000", "96"]:
            header = bytearray(96)
            header[4:12] = b"eGON.FEL"
            header[20:24] = b"SPL\x03"
            struct.pack_into("<I", header, 36, self.dram_mib)
            Path(args[3]).write_bytes(header)
            return subprocess.CompletedProcess(command, 0, "", "")
        if args[:3] == ["writel", kernel_upload.WDT_CFG, "1"]:
            return subprocess.CompletedProcess(command, 0, "0x000000b1\n", "")
        if args[:3] == ["writel", kernel_upload.WDT_MODE, "0"]:
            return subprocess.CompletedProcess(command, 0, "0x00000000\n", "")
        if args[:3] == ["writel", kernel_upload.WDT_CTRL, kernel_upload.WDT_RELOAD]:
            index = len(self.uploads)
            if index == self.timeout_at:
                raise subprocess.TimeoutExpired(command, kwargs["timeout"])
            address = int(args[args.index("write") + 1], 16)
            data = Path(args[args.index("write") + 2]).read_bytes()
            self.uploads.append((address, data))
            if index == self.corrupt_at:
                data = data[:-1] + bytes([data[-1] ^ 1])
            Path(args[args.index("read") + 3]).write_bytes(data)
            return subprocess.CompletedProcess(command, 0, "", "")
        raise AssertionError(f"Unexpected FEL command: {args}")


class FelKernelUploadTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        initializer = bytearray(kernel_upload.CHUNK_SIZE + 7)
        initializer[56:60] = b"ARMd"
        self.extent = len(initializer) + 4096
        struct.pack_into("<QQQ", initializer, 8, TEXT_OFFSET,
                         self.extent, FLAGS)
        initializer[64:] = bytes((i * 7) & 255 for i in range(len(initializer) - 64))
        self.initializer = self.file("initializer.bin", bytes(initializer))
        self.kernel = self.file("kernel.bin", b"K" * 300)
        self.tree = self.file("tree.bin", b"T" * 512)
        args = bytearray(4096)
        struct.pack_into("<14I", args, 0, 0x00040001, 0xc0000000,
                         0x50000000, 0x07400000, 0x506c0000, 0x47c00000,
                         0, 2880, 720, 1440, 32, 0, 0xc0670000, 512)
        self.bootargs = self.file("bootargs.bin", bytes(args))
        self.adapter = self.file("adapter.bin", b"A" * 90)
        spl = bytearray(128)
        spl[4:12] = b"eGON.BT0"
        spl[20:24] = b"SPL\x02"
        struct.pack_into("<II", spl, 12, 0x5F0A6C39, len(spl))
        struct.pack_into("<I", spl, 12,
                         sum(struct.unpack("<32I", spl)) & 0xffffffff)
        self.spl = self.file("spl.bin", bytes(spl))
        self.spl_sha = sha(bytes(spl))
        self.manifest = self.root / "manifest.json"
        self.document = {
            "schema_version": 1,
            "initializer": {"path": self.initializer.name,
                            "sha256": sha(self.initializer.read_bytes()),
                            "load_address": "0x40080000", "extent_bytes": self.extent},
            "loads": [
                self.load("kernel", self.kernel, 0x50000000),
                self.load("device-tree", self.tree, 0x50670000),
                self.load("bootargs", self.bootargs, 0x50678000),
                self.load("native-adapter", self.adapter, 0x50680000),
            ],
        }
        self.save_manifest()

    def file(self, name, data):
        path = self.root / name
        path.write_bytes(data)
        return path

    def load(self, name, path, address):
        return {"name": name, "path": path.name,
                "sha256": sha(path.read_bytes()), "load_address": hex(address),
                "reserved_bytes": 4096}

    def save_manifest(self):
        self.manifest.write_text(json.dumps(self.document))

    def upload(self, fake, name="run"):
        fake.report_path = self.root / name / "report.json"
        return kernel_upload.upload(Path("/fake/sunxi-fel"), "003:010",
                                    self.manifest, self.spl, self.spl_sha,
                                    self.root / name, fake)

    def test_plan_only_checks_layout_hashes_and_never_needs_fel(self):
        plan, artifacts, _ = kernel_upload.review(self.manifest, self.spl,
                                                   self.spl_sha)
        self.assertTrue(plan["plan_only"])
        self.assertEqual(plan["image"]["entry_address"], "0x40080000")
        self.assertEqual(plan["artifacts"][0]["reserved_bytes"], self.extent)
        self.assertEqual([item["name"] for item in artifacts],
                         ["initializer", "kernel", "device-tree", "bootargs",
                          "native-adapter"])
        result = subprocess.run(
            [sys.executable, str(ROOT / "scripts/run_pinephone_fel_kernel_upload.py"),
             "--manifest", str(self.manifest), "--spl", str(self.spl),
             "--expected-spl-sha256", self.spl_sha,
             "--sunxi-fel", "/definitely/missing/sunxi-fel"],
            capture_output=True, text=True, check=True)
        self.assertTrue(json.loads(result.stdout)["plan_only"])

    def test_one_spl_all_blobs_chunk_verified_and_zero_padded(self):
        fake = FakeFel()
        report = self.upload(fake)
        self.assertTrue(report["passed"])
        self.assertTrue(report["upload_verified"])
        self.assertEqual(report["watchdog_state"], "disabled")
        self.assertEqual(fake.spl_count, 1)
        self.assertEqual(len(fake.uploads), 6)
        self.assertEqual([address for address, _ in fake.uploads],
                         [0x40080000, 0x400a0000, 0x50000000, 0x50670000,
                          0x50678000, 0x50680000])
        self.assertEqual(fake.uploads[2][1], b"K" * 300 + bytes(4096 - 300))
        self.assertEqual(fake.uploads[1][1][7:], bytes(4096))
        self.assertTrue(all(item["verified"] for item in report["artifact_results"]))
        self.assertEqual(report["artifact_results"][1]["padding_verified_bytes"],
                         4096 - 300)
        self.assertEqual([timeout for args, timeout in fake.calls if "write" in args],
                         [kernel_upload.ARMED_DEADLINE] * 6)
        self.assertEqual(report["device"], "003:010")
        self.assertFalse(report["execution_requested"])
        self.assertFalse(report["storage_write_requested"])
        self.assertEqual(guard.checked_upload(self.root / "run/report.json",
                                               sha(self.initializer.read_bytes()),
                                               "003:010")["passed"], True)

    def test_corruption_and_timeout_leave_watchdog_armed_and_stop(self):
        for kind, fake in (("corrupt", FakeFel(corrupt_at=1)),
                           ("timeout", FakeFel(timeout_at=1))):
            with self.subTest(kind=kind):
                report = self.upload(fake, kind)
                self.assertFalse(report["passed"])
                self.assertFalse(report["upload_verified"])
                self.assertEqual(report["watchdog_state"], "armed-16s")
                self.assertEqual(report["device_state"], "unknown")
                self.assertEqual(fake.spl_count, 1)
                self.assertFalse(any(args[:3] == ["writel", kernel_upload.WDT_MODE, "0"]
                                     for args, _ in fake.calls))

    def test_rejects_symlink_bad_hash_overlap_and_header_extent(self):
        link = self.root / "linked-kernel.bin"
        link.symlink_to(self.kernel)
        self.document["loads"][0]["path"] = link.name
        self.save_manifest()
        with self.assertRaisesRegex(ValueError, "symlink"):
            kernel_upload.review(self.manifest, self.spl, self.spl_sha)
        self.document["loads"][0]["path"] = self.kernel.name
        self.document["loads"][0]["sha256"] = "0" * 64
        self.save_manifest()
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            kernel_upload.review(self.manifest, self.spl, self.spl_sha)
        self.document["loads"][0]["sha256"] = sha(self.kernel.read_bytes())
        self.document["loads"][3]["load_address"] = "0x50678000"
        self.save_manifest()
        with self.assertRaisesRegex(ValueError, "overlap"):
            kernel_upload.review(self.manifest, self.spl, self.spl_sha)
        self.document["loads"][3]["load_address"] = "0x50680000"
        self.document["initializer"]["extent_bytes"] += 1
        self.save_manifest()
        with self.assertRaisesRegex(ValueError, "Image header"):
            kernel_upload.review(self.manifest, self.spl, self.spl_sha)

    def test_small_dram_prevents_writes_and_watchdog_arm(self):
        fake = FakeFel(dram_mib=256)
        report = self.upload(fake)
        self.assertFalse(report["passed"])
        self.assertEqual(report["watchdog_state"], "not-armed")
        self.assertEqual(fake.uploads, [])
        self.assertEqual(fake.spl_count, 1)

    def test_exact_512_mib_floor_is_accepted(self):
        report = self.upload(FakeFel(dram_mib=512))
        self.assertTrue(report["passed"])
        self.assertEqual(report["dram_mib"], 512)


if __name__ == "__main__":
    unittest.main()
