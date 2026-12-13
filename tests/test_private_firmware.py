"""Synthetic checks for the locally run firmware decoder."""

from pathlib import Path
import struct
import tempfile
import unittest
import zlib

from applehv.private_firmware import (
    PreparationError, aes_cbc_decrypt, decompress_lzss, key_fields,
)


class PrivateFirmwareTests(unittest.TestCase):
    def test_aes_cbc_nist_vector(self):
        key = bytes.fromhex('2b7e151628aed2a6abf7158809cf4f3c')
        iv = bytes.fromhex('000102030405060708090a0b0c0d0e0f')
        cipher = bytes.fromhex('7649abac8119b246cee98e9b12e9197d')
        plain = bytes.fromhex('6bc1bee22e409f96e93d7e117393172a')
        self.assertEqual(aes_cbc_decrypt(cipher, key, iv), plain)

    def test_complzss_literal_and_checksum(self):
        payload = b'\x07ABC'
        header = b'complzss' + struct.pack('>III', zlib.adler32(b'ABC'), 3, len(payload))
        image = header.ljust(0x180, b'\0') + payload
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / 'source'
            target = Path(directory) / 'target'
            source.write_bytes(image)
            result = decompress_lzss(source, target)
            self.assertEqual(target.read_bytes(), b'ABC')
            self.assertEqual(result['bytes'], 3)
            source.write_bytes(image[:8] + b'\0\0\0\0' + image[12:])
            with self.assertRaises(PreparationError):
                decompress_lzss(source, target)

    def test_key_page_must_match_selected_build(self):
        profile = {'device': 'iPhone1,1', 'version': '3.1.3', 'build': '7E18'}
        page = ('|Device=iPhone1,1\n|Version=3.1.3\n|Build=7E18\n'
                '|RootFS=synthetic\n|RootFSKey=' + 'a' * 72)
        self.assertEqual(key_fields(page, profile)['RootFS'], 'synthetic')
        with self.assertRaises(PreparationError):
            key_fields(page.replace('7E18', '4A102'), profile)
        with self.assertRaises(PreparationError):
            key_fields(page + '\n|RootFS=second', profile)


if __name__ == '__main__':
    unittest.main()
