#!/usr/bin/env python3
"""Read stock HFS metadata from a locally verified private volume."""
import hashlib
import struct
from pathlib import Path


def u16(data, offset):
    return struct.unpack_from('>H', data, offset)[0]


def u32(data, offset):
    return struct.unpack_from('>I', data, offset)[0]


def u64(data, offset):
    return struct.unpack_from('>Q', data, offset)[0]


def sha(path):
    with Path(path).open('rb') as handle:
        return hashlib.file_digest(handle, 'sha256').hexdigest()


class Volume:
    def __init__(self, path):
        self.path = Path(path)
        self.handle = self.path.open('rb')
        self.size = self.path.stat().st_size
        self.header = self.read(1024, 512)
        self.alternate = self.read(self.size - 1024, 512)
        assert self.header[:4] in (b'HX\x00\x05', b'H+\x00\x04')
        self.block_size = u32(self.header, 40)
        assert self.block_size * u32(self.header, 44) == self.size
        catalog = self.fork(self.header, 272)
        node_size = u16(catalog, 32)
        total_nodes = u32(catalog, 36)
        expected_records = u32(catalog, 20)
        node_id = u32(catalog, 24)
        visited = set()
        records_seen = 0
        by_id = {}
        while node_id:
            assert node_id not in visited and node_id < total_nodes
            visited.add(node_id)
            node = catalog[node_id * node_size:(node_id + 1) * node_size]
            assert len(node) == node_size and node[8] == 255
            count = u16(node, 10)
            for index in range(count):
                start = u16(node, node_size - 2 * (index + 1))
                end = u16(node, node_size - 2 * (index + 2))
                assert 14 <= start < end <= node_size - 2 * (count + 1)
                record = node[start:end]
                data_offset = (2 + u16(record, 0) + 1) & ~1
                record_type = u16(record, data_offset)
                records_seen += 1
                if record_type not in (1, 2):
                    assert record_type in (3, 4)
                    continue
                parent = u32(record, 2)
                name = record[8:8 + 2 * u16(record, 6)].decode('utf-16be')
                data = record[data_offset:]
                cnid = u32(data, 8)
                assert cnid not in by_id
                item = {
                    'cnid': cnid, 'parent': parent, 'name': name,
                    'record_type': record_type, 'flags': u16(data, 2),
                    'uid': u32(data, 32), 'gid': u32(data, 36),
                    'admin_flags': data[40], 'owner_flags': data[41],
                    'mode': u16(data, 42), 'mtime_hfs': u32(data, 16),
                    'bytes': u64(data, 88) if record_type == 2 else 0,
                    'resource_bytes': u64(data, 168) if record_type == 2 else 0,
                    '_data': data,
                    '_mode_physical_offset': self.fork_offset(self.header, 272,
                        node_id * node_size + start + data_offset + 42),
                }
                by_id[cnid] = item
            node_id = u32(node, 0)
        assert records_seen == expected_records

        def path_for(cnid, active):
            if cnid == 2:
                return ''
            assert cnid not in active
            item = by_id[cnid]
            parent_path = path_for(item['parent'], active | {cnid})
            assert '/' not in item['name']
            return '/'.join(filter(None, (parent_path, item['name'])))

        self.entries = {}
        for cnid, item in by_id.items():
            path = path_for(cnid, set())
            assert path not in self.entries
            item['path'] = path
            self.entries[path] = item

    def read(self, offset, size):
        assert 0 <= offset <= self.size and 0 <= size <= self.size - offset
        self.handle.seek(offset)
        result = self.handle.read(size)
        assert len(result) == size
        return result

    def fork(self, data, offset):
        length = u64(data, offset)
        total_blocks = u32(data, offset + 12)
        extents = [struct.unpack_from('>II', data, offset + 16 + i * 8)
                   for i in range(8)]
        assert sum(count for start, count in extents) == total_blocks, 'overflow extents unsupported'
        result = b''.join(self.read(start * self.block_size, count * self.block_size)
                          for start, count in extents if count)
        assert len(result) >= length
        return result[:length]

    def fork_offset(self, data, offset, logical_offset):
        assert logical_offset < u64(data, offset)
        for index in range(8):
            start, count = struct.unpack_from('>II', data, offset + 16 + index * 8)
            length = count * self.block_size
            if logical_offset < length:
                return start * self.block_size + logical_offset
            logical_offset -= length
        raise AssertionError('Fork offset exceeds inline extents')

    def contents(self, item):
        assert item['record_type'] == 2
        return self.fork(item['_data'], 88)

    def public(self, item):
        result = {key: value for key, value in item.items() if not key.startswith('_')}
        if item['record_type'] == 2:
            data = self.contents(item)
            result['sha256'] = hashlib.sha256(data).hexdigest()
            if item['mode'] & 0o170000 == 0o120000:
                result['symlink_target'] = data.decode()
        return result

    def header_report(self):
        def report(data):
            return {'signature': data[:2].decode(), 'attributes': f'0x{u32(data, 4):08x}',
                    'clean_unmount': bool(u32(data, 4) & 0x100),
                    'journaled': bool(u32(data, 4) & 0x2000),
                    'last_mounted': data[8:12].decode('ascii', 'replace'),
                    'files': u32(data, 32), 'directories': u32(data, 36),
                    'block_size': u32(data, 40), 'blocks': u32(data, 44),
                    'free_blocks': u32(data, 48)}
        return {'primary': report(self.header), 'alternate': report(self.alternate)}

    def close(self):
        self.handle.close()
