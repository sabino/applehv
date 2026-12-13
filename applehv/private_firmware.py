"""Prepare user-supplied legacy firmware in a local work directory.

Only original algorithms and metadata are distributed. Key pages, IPSWs and
decoded outputs are local inputs and outputs, never imported into the source.
"""

from __future__ import annotations

import ctypes
import ctypes.util
import hashlib
import hmac
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import urllib.parse
import urllib.request
import zipfile
import zlib

from applehv.firmware import inspect_img3, inspect_ipsw, inspect_8900, sha256


KEY_API = 'https://theapplewiki.com/api.php'
CHUNK = 1024 * 1024


class PreparationError(ValueError):
    """An input or tool failed a reproducibility check."""


def fetch_wikitext(page: str) -> tuple[str, bytes, str]:
    query = urllib.parse.urlencode({
        'action': 'parse', 'page': page, 'prop': 'wikitext', 'format': 'json',
    })
    url = f'{KEY_API}?{query}'
    request = urllib.request.Request(url, headers={'User-Agent': 'AppleHV-public-reproduction/0.1'})
    with urllib.request.urlopen(request, timeout=30) as response:
        raw = response.read(2 * 1024 * 1024 + 1)
    if len(raw) > 2 * 1024 * 1024:
        raise PreparationError('Key page exceeds 2 MiB')
    parsed = json.loads(raw)['parse']
    if parsed['title'] != page:
        raise PreparationError(f'Unexpected key page title for {page}')
    return parsed['wikitext']['*'], raw, url


def read_wikitext(path: Path, page: str) -> tuple[str, bytes, str]:
    raw = path.read_bytes()
    if len(raw) > 2 * 1024 * 1024:
        raise PreparationError('Local key page exceeds 2 MiB')
    parsed = json.loads(raw)['parse']
    if parsed['title'] != page:
        raise PreparationError(f'Unexpected local key page title for {page}')
    return parsed['wikitext']['*'], raw, f'local:{path.name}'


def key_fields(text: str, profile: dict) -> dict[str, str]:
    fields = {}
    for line in text.splitlines():
        match = re.fullmatch(r'\s*\|\s*([A-Za-z0-9]+)\s*=\s*(.*?)\s*', line)
        if match:
            name, value = match.groups()
            if name in fields:
                raise PreparationError(f'Duplicate key field: {name}')
            fields[name] = value
    expected = (profile['device'], profile['version'], profile['build'])
    actual = tuple(fields.get(name) for name in ('Device', 'Version', 'Build'))
    if actual != expected:
        raise PreparationError('Key page device, version or build mismatch')
    if not re.fullmatch(r'[0-9a-fA-F]{72}', fields.get('RootFSKey', '')):
        raise PreparationError('Missing or malformed RootFSKey')
    if not re.fullmatch(r'[A-Za-z0-9-]+', fields.get('RootFS', '')):
        raise PreparationError('Missing or malformed RootFS filename')
    return fields


def legacy_img2_key(text: str) -> bytes:
    section = re.search(r'===\s*Key 0x837\s*===\s*(.*?)(?=\n===|\Z)', text, re.S)
    if not section:
        raise PreparationError('Key 0x837 section missing')
    match = re.search(r'resulting in\s+0x([0-9a-fA-F]{32})\b', section.group(1))
    if not match:
        raise PreparationError('Key 0x837 derivation result missing')
    return bytes.fromhex(match.group(1))


def aes_cbc_decrypt(data: bytes, key: bytes, iv: bytes) -> bytes:
    if len(data) % 16 or len(key) not in (16, 24, 32) or len(iv) != 16:
        raise PreparationError('AES-CBC input length or key geometry is invalid')
    library = ctypes.util.find_library('crypto')
    if not library:
        raise PreparationError('OpenSSL libcrypto is required')
    crypto = ctypes.CDLL(library)
    crypto.AES_set_decrypt_key.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
    crypto.AES_set_decrypt_key.restype = ctypes.c_int
    crypto.AES_cbc_encrypt.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                       ctypes.c_size_t, ctypes.c_void_p,
                                       ctypes.c_void_p, ctypes.c_int]
    schedule = (ctypes.c_uint32 * 61)()
    if crypto.AES_set_decrypt_key(key, len(key) * 8, schedule):
        raise PreparationError('OpenSSL rejected the AES key')
    output = ctypes.create_string_buffer(len(data))
    state = ctypes.create_string_buffer(iv)
    crypto.AES_cbc_encrypt(data, output, len(data), schedule, state, 0)
    return output.raw


def extract_archive(ipsw: Path, destination: Path, profile: dict) -> dict:
    inventory = inspect_ipsw(ipsw)
    if (inventory['container_sha256'] != profile['sha256'] or
            inventory['size_bytes'] != profile['size']):
        raise PreparationError('IPSW does not match the selected recorded archive')
    metadata = inventory['metadata'].get('Restore.plist', {})
    if tuple(metadata.get(name) for name in
             ('ProductType', 'ProductVersion', 'ProductBuildVersion')) != (
                 profile['device'], profile['version'], profile['build']):
        raise PreparationError('Restore.plist does not identify the selected build')
    destination.mkdir(parents=True, exist_ok=False)
    records = []
    with zipfile.ZipFile(ipsw) as archive:
        for member in inventory['members']:
            name = member['name']
            if name.endswith('/'):
                continue
            target = destination / name
            target.parent.mkdir(parents=True, exist_ok=True)
            digest = hashlib.sha256()
            size = 0
            with archive.open(name) as source, target.open('xb') as output:
                for chunk in iter(lambda: source.read(CHUNK), b''):
                    output.write(chunk)
                    digest.update(chunk)
                    size += len(chunk)
            if size != member['size_bytes']:
                raise PreparationError(f'ZIP member size mismatch: {name}')
            records.append({'path': name, 'bytes': size, 'sha256': digest.hexdigest()})
    if sha256(ipsw) != profile['sha256']:
        raise PreparationError('Original IPSW changed during extraction')
    return {'archive_sha256': profile['sha256'], 'members': records}


def decrypt_img3(components: Path, destination: Path, fields: dict) -> list[dict]:
    destination.mkdir(parents=True, exist_ok=False)
    records = []
    for source in sorted(components.rglob('*')):
        if not source.is_file() or not (source.name.endswith('.img3') or
                                        source.name.endswith('.dfu') or
                                        source.name.startswith('kernelcache.')):
            continue
        if source.read_bytes()[:4] != b'3gmI':
            continue
        metadata = inspect_img3(source)
        data = metadata['data']
        length = data['payload_size_bytes']
        read_length = (length + 15) & ~15 if metadata['keybag_present'] else length
        if read_length > data['size_bytes'] - 12:
            raise PreparationError(f'IMG3 DATA padding is incomplete: {source.name}')
        with source.open('rb') as stream:
            stream.seek(data['payload_offset'])
            payload = stream.read(read_length)
        if len(payload) != read_length:
            raise PreparationError(f'IMG3 DATA is truncated: {source.name}')
        if metadata['keybag_present']:
            matches = [name for name, value in fields.items()
                       if not name.endswith(('IV', 'Key')) and
                       Path(value).name in (source.name, source.stem) and
                       name + 'Key' in fields and name + 'IV' in fields]
            if len(matches) != 1:
                raise PreparationError(f'No unique published key for {source.name}')
            name = matches[0]
            try:
                key = bytes.fromhex(fields[name + 'Key'])
                iv = bytes.fromhex(fields[name + 'IV'])
            except ValueError as exc:
                raise PreparationError(f'Malformed published key for {source.name}') from exc
            payload = aes_cbc_decrypt(payload, key, iv)[:length]
        target = destination / source.relative_to(components)
        target = target.with_name(target.name + '.data')
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(payload)
        records.append({'path': str(target.relative_to(destination)),
                        'bytes': len(payload), 'sha256': sha256(target),
                        'encrypted_container': metadata['keybag_present']})
    if not records:
        raise PreparationError('No IMG3 payloads found')
    return records


def decrypt_8900(components: Path, destination: Path, key: bytes) -> list[dict]:
    destination.mkdir(parents=True, exist_ok=False)
    records = []
    for source in sorted(components.rglob('*')):
        if not source.is_file() or source.suffix not in ('.img2', '.s5l8900xrb'):
            continue
        metadata = inspect_8900(source)
        if metadata['format'] != 3:
            continue
        with source.open('rb') as stream:
            stream.seek(metadata['payload_offset'])
            encrypted = stream.read(metadata['payload_size_bytes'])
        payload = aes_cbc_decrypt(encrypted, key, bytes(16))
        target = destination / (source.name + '.8900-payload')
        target.write_bytes(payload)
        record = {'path': target.name, 'bytes': len(payload), 'sha256': sha256(target)}
        if payload[:4] == struct.pack('<I', 0x496d6732):
            padded, length = struct.unpack_from('<II', payload, 16)
            expected_crc = struct.unpack_from('<I', payload, 0x64)[0]
            if (zlib.crc32(payload[:0x64]) != expected_crc or
                    not 0 <= length <= padded <= len(payload) - 0x400):
                raise PreparationError(f'Invalid IMG2 payload: {source.name}')
            raw = payload[0x400:0x400 + length]
            raw_target = destination / (source.name + '.raw')
            raw_target.write_bytes(raw)
            record.update(raw_path=raw_target.name, raw_sha256=sha256(raw_target))
        records.append(record)
    if not records:
        raise PreparationError('No encrypted 8900 payloads found')
    return records


def decrypt_root_dmg(source: Path, destination: Path, key_hex: str) -> dict:
    key = bytes.fromhex(key_hex)
    if len(key) != 36:
        raise PreparationError('Root filesystem key must have 36 bytes')
    source_hash = sha256(source)
    with source.open('rb') as encrypted, destination.open('xb') as output:
        header = encrypted.read(80)
        if header[:8] != b'encrcdsa' or struct.unpack_from('>I', header, 8)[0] != 2:
            raise PreparationError('Expected FileVault v2 disk image')
        block = struct.unpack_from('>I', header, 52)[0]
        size, offset = struct.unpack_from('>QQ', header, 56)
        if (block != 4096 or offset % block or
                offset + ((size + block - 1) // block) * block > source.stat().st_size):
            raise PreparationError('Encrypted disk image geometry is invalid')
        encrypted.seek(offset)
        for counter in range((size + block - 1) // block):
            cipher = encrypted.read(block)
            if len(cipher) != block:
                raise PreparationError('Encrypted disk image block is truncated')
            iv = hmac.new(key[16:], struct.pack('>I', counter), hashlib.sha1).digest()[:16]
            output.write(aes_cbc_decrypt(cipher, key[:16], iv)[:min(block, size - counter * block)])
    with destination.open('rb') as decoded:
        decoded.seek(-512, os.SEEK_END)
        if decoded.read(4) != b'koly':
            raise PreparationError('Decrypted disk image lacks the UDIF trailer')
    if sha256(source) != source_hash:
        raise PreparationError('Encrypted disk image changed during decoding')
    return {'source_sha256': source_hash, 'bytes': size, 'sha256': sha256(destination)}


def expand_dmg(source: Path, destination: Path, member: str) -> dict:
    if not shutil.which('7z'):
        raise PreparationError('7z with DMG support is required')
    with destination.open('xb') as output:
        result = subprocess.run(['7z', 'x', '-so', '-tDmg', str(source), member],
                                stdout=output, stderr=subprocess.PIPE)
    if result.returncode:
        raise PreparationError('7z failed to expand the decrypted disk image')
    return {'member': member, 'bytes': destination.stat().st_size,
            'sha256': sha256(destination)}


def decompress_lzss(source: Path, destination: Path) -> dict:
    data = source.read_bytes()
    if data[:8] != b'complzss' or len(data) < 0x180:
        raise PreparationError('Expected complzss kernel payload')
    checksum, wanted, compressed = struct.unpack_from('>III', data, 8)
    if wanted > 32 * 1024 * 1024 or compressed > len(data) - 0x180:
        raise PreparationError('Invalid complzss declared lengths')
    encoded = data[0x180:0x180 + compressed]
    ring = bytearray(b' ' * 4096)
    position = 4096 - 18
    offset = 0
    flags = 0
    decoded = bytearray()
    while offset < len(encoded) and len(decoded) < wanted:
        flags >>= 1
        if flags & 0x100 == 0:
            flags = encoded[offset] | 0xff00
            offset += 1
        if flags & 1:
            value = encoded[offset]
            offset += 1
            decoded.append(value)
            ring[position] = value
            position = (position + 1) & 4095
        else:
            if offset + 1 >= len(encoded):
                break
            low, high = encoded[offset:offset + 2]
            offset += 2
            start = low | ((high & 0xf0) << 4)
            for index in range((high & 15) + 3):
                if len(decoded) >= wanted:
                    raise PreparationError('complzss output exceeds declared size')
                value = ring[(start + index) & 4095]
                decoded.append(value)
                ring[position] = value
                position = (position + 1) & 4095
    if len(decoded) != wanted or zlib.adler32(decoded) != checksum:
        raise PreparationError('complzss length or Adler-32 mismatch')
    destination.write_bytes(decoded)
    return {'bytes': len(decoded), 'sha256': sha256(destination)}


def prepare(ipsw: Path, destination: Path, profile: dict,
            key_source: Path | None = None, aes_source: Path | None = None) -> dict:
    destination.mkdir(parents=True, exist_ok=False, mode=0o700)
    page = profile['key_page']
    wikitext, raw_page, source_url = (read_wikitext(key_source, page) if key_source
                                      else fetch_wikitext(page))
    fields = key_fields(wikitext, profile)
    private_source = destination / 'key-source.json'
    private_source.write_bytes(raw_page)
    private_source.chmod(0o600)
    manifest = {'profile': profile['device'] + '/' + profile['build'],
                'source_url': source_url,
                'source_sha256': hashlib.sha256(raw_page).hexdigest(),
                'keys_emitted': False}
    components = destination / 'components'
    manifest['archive'] = extract_archive(ipsw, components, profile)
    if profile['version'] == '3.1.3':
        payloads = destination / 'payloads'
        manifest['payloads'] = decrypt_img3(components, payloads, fields)
        kernel_source = payloads / 'kernelcache.release.s5l8900x.data'
    else:
        aes_page = 'AES Keys'
        aes_text, aes_raw, aes_url = (read_wikitext(aes_source, aes_page) if aes_source
                                      else fetch_wikitext(aes_page))
        aes_file = destination / 'aes-key-source.json'
        aes_file.write_bytes(aes_raw)
        aes_file.chmod(0o600)
        manifest['aes_source_url'] = aes_url
        manifest['aes_source_sha256'] = hashlib.sha256(aes_raw).hexdigest()
        payloads = destination / 'payloads'
        manifest['payloads'] = decrypt_8900(components, payloads,
                                            legacy_img2_key(aes_text))
        kernel_source = payloads / 'kernelcache.release.s5l8900xrb.8900-payload'
    root_source = components / (fields['RootFS'] + '.dmg')
    if not root_source.is_file():
        raise PreparationError('Published root image is absent from the IPSW')
    root_dmg = destination / 'root.decrypted.dmg'
    manifest['root_dmg'] = decrypt_root_dmg(root_source, root_dmg, fields['RootFSKey'])
    if manifest['root_dmg']['sha256'] != profile['root_dmg_sha256']:
        raise PreparationError('Decrypted root DMG differs from recorded output')
    root_hfs = destination / 'root.hfs'
    manifest['root_hfs'] = expand_dmg(root_dmg, root_hfs, profile['dmg_member'])
    if manifest['root_hfs']['sha256'] != profile['root_hfs_sha256']:
        raise PreparationError('Expanded root HFS differs from recorded output')
    kernel = destination / 'kernel.macho'
    manifest['kernel'] = decompress_lzss(kernel_source, kernel)
    if manifest['kernel']['sha256'] != profile['kernel_sha256']:
        raise PreparationError('Kernel differs from recorded output')
    (destination / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest


def extract_userland(root_hfs: Path, destination: Path, profile: dict,
                     hfsplus: Path) -> dict:
    """Copy exact activation inputs from a checked private HFS image."""
    if sha256(root_hfs) != profile['root_hfs_sha256']:
        raise PreparationError('Root HFS does not match the selected profile')
    if not hfsplus.is_file():
        raise PreparationError('Build the pinned xpwn hfsplus tool first')
    inputs = profile.get('userland')
    if not inputs:
        raise PreparationError('No activation-input inventory for this profile')
    destination.mkdir(parents=True, exist_ok=False, mode=0o700)
    files = []
    for name, record in inputs.items():
        output = destination / name
        result = subprocess.run([str(hfsplus), str(root_hfs), 'extract',
                                 record['hfs_path'], str(output)],
                                capture_output=True)
        if result.returncode or not output.is_file() or output.is_symlink():
            raise PreparationError(f'HFS extraction failed for {name}')
        output.chmod(0o600)
        observed = sha256(output)
        if observed != record['sha256']:
            raise PreparationError(f'Extracted {name} differs from recorded output')
        files.append({'name': name, 'hfs_path': record['hfs_path'],
                      'bytes': output.stat().st_size, 'sha256': observed})
    manifest = {'profile': profile['device'] + '/' + profile['build'],
                'root_hfs_sha256': profile['root_hfs_sha256'], 'files': files}
    (destination / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    return manifest
