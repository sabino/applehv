"""Synthetic boot-bundle checks; no Apple input or block device."""

import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

from scripts.build_pinephone_uboot_bundle import (BOOTI_TEXT_OFFSET, build,
                                                 legacy_script)
from scripts.check_pinephone_nuttx_lcd_image import FLAGS, TEXT_OFFSET


def sha(data):
    return hashlib.sha256(data).hexdigest()


class PinephoneUbootBundleTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        image = bytearray(128)
        image[56:60] = b"ARMd"
        self.extent = len(image) + 4096
        struct.pack_into("<QQQ", image, 8, TEXT_OFFSET, self.extent, FLAGS)
        self.initializer = self.file("initializer.bin", bytes(image))
        self.kernel = self.file("kernel.bin", b"K" * 300)
        self.tree = self.file("device-tree.bin", b"T" * 512)
        args = bytearray(4096)
        struct.pack_into("<14I", args, 0, 0x00040001, 0xc0000000,
                         0x50000000, 0x07400000, 0x506c0000, 0x47c00000,
                         0, 2880, 720, 1440, 32, 0, 0xc0670000, 512)
        self.bootargs = self.file("bootargs.bin", bytes(args))
        self.adapter = self.file("storage.bin", b"S" * 90)
        fdt = bytearray(40)
        struct.pack_into(">II", fdt, 0, 0xd00dfeed, len(fdt))
        self.dtb = self.file("board.dtb", bytes(fdt))
        self.manifest = self.root / "manifest.json"
        self.document = {"schema_version": 1,
                         "initializer": {"path": self.initializer.name,
                                         "sha256": sha(self.initializer.read_bytes()),
                                         "load_address": "0x40080000",
                                         "extent_bytes": self.extent},
                         "loads": [self.load("kernel", self.kernel, 0x50000000),
                                   self.load("device-tree", self.tree, 0x50670000),
                                   self.load("bootargs", self.bootargs, 0x50678000),
                                   self.load("storage", self.adapter, 0x50680000)]}
        self.save()

    def file(self, name, data):
        path = self.root / name
        path.write_bytes(data)
        return path

    @staticmethod
    def load(name, path, address):
        return {"name": name, "path": path.name,
                "sha256": sha(path.read_bytes()),
                "load_address": hex(address), "reserved_bytes": 4096}

    def save(self):
        self.manifest.write_text(json.dumps(self.document))

    def test_legacy_script_header_checksums_and_payload(self):
        command = "echo test\n"
        blob = legacy_script(command)
        self.assertEqual(len(blob), 64 + 8 + len(command))
        header = bytearray(blob[:64])
        magic, checksum, timestamp, length, load, entry, data_crc = \
            struct.unpack_from(">7I", header)
        self.assertEqual((magic, timestamp, length, load, entry),
                         (0x27051956, 0, len(command) + 8, 0, 0))
        self.assertEqual(data_crc, zlib.crc32(blob[64:]))
        struct.pack_into(">I", header, 4, 0)
        self.assertEqual(checksum, zlib.crc32(header))
        self.assertEqual(blob[28:32], bytes((5, 2, 6, 0)))
        self.assertEqual(struct.unpack_from(">II", blob, 64),
                         (len(command), 0))
        self.assertEqual(blob[72:], command.encode("ascii"))

    def test_bundle_copies_every_checked_input_and_load_address(self):
        before = {path.name: sha(path.read_bytes()) for path in
                  (self.initializer, self.kernel, self.tree, self.bootargs,
                   self.adapter, self.dtb)}
        out = self.root / "bundle"
        report = build(self.manifest, self.dtb, before[self.dtb.name], out)
        self.assertTrue(report["bundle_prepared"])
        self.assertFalse(report["physical_executed"])
        self.assertFalse(report["storage_written"])
        command = (out / "boot.cmd").read_text()
        for name, address in (("initializer", 0x40080000),
                              ("kernel", 0x50000000),
                              ("device-tree", 0x50670000),
                              ("bootargs", 0x50678000),
                              ("storage", 0x50680000)):
            self.assertIn(f"0x{address:x} /native/{name}.bin", command)
            source = self.initializer if name == "initializer" else {
                "kernel": self.kernel, "device-tree": self.tree,
                "bootargs": self.bootargs, "storage": self.adapter}[name]
            if name != "initializer":
                self.assertEqual((out / "native" / (name + ".bin")).read_bytes(),
                                 source.read_bytes())
        self.assertIn("booti 0x40080000 - 0x4fa00000", command)
        self.assertEqual((out / "native/board.dtb").read_bytes(),
                         self.dtb.read_bytes())
        staged_initializer = (out / "native/initializer.bin").read_bytes()
        expected_initializer = bytearray(self.initializer.read_bytes())
        struct.pack_into("<Q", expected_initializer, 8, BOOTI_TEXT_OFFSET)
        self.assertEqual(staged_initializer, bytes(expected_initializer))
        self.assertEqual(before, {path.name: sha(path.read_bytes()) for path in
                                  (self.initializer, self.kernel, self.tree,
                                   self.bootargs, self.adapter, self.dtb)})
        with self.assertRaises(FileExistsError):
            build(self.manifest, self.dtb, before[self.dtb.name], out)

    def test_colliding_modules_rejected_before_output(self):
        display = self.file("display.bin", b"D" * 17)
        self.document["loads"].append(self.load("display", display, 0x50680000))
        self.save()
        out = self.root / "collision"
        with self.assertRaises(ValueError):
            build(self.manifest, self.dtb, sha(self.dtb.read_bytes()), out)
        self.assertFalse(out.exists())

    def test_qemu_video_geometry_rejected_for_physical_bundle(self):
        args = bytearray(self.bootargs.read_bytes())
        struct.pack_into("<IIIII", args, 0x14, 0x57e00000, 1, 1280, 320, 480)
        self.bootargs.write_bytes(args)
        self.document["loads"][2]["sha256"] = sha(args)
        self.save()
        with self.assertRaisesRegex(ValueError, "Boot video"):
            build(self.manifest, self.dtb, sha(self.dtb.read_bytes()),
                  self.root / "wrong-video")

    def test_dtb_hash_mismatch_rejected_before_output(self):
        with self.assertRaisesRegex(ValueError, "DTB SHA-256"):
            build(self.manifest, self.dtb, "0" * 64,
                  self.root / "bad-dtb")


if __name__ == "__main__":
    unittest.main()
