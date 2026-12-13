"""Numeric ABI facts for a software JPEG endpoint behind stock 7E18 IPC."""
import hashlib
import re

SYMBOLS = {'provider_vtable','client_vtable','get_loop','new_client',
           'close_client','init','set_name'}
HOOKS = ('decode_init','decode','encode_init','encode')

def verify_kernel_jpeg_bindings(contract, profile, read):
    if profile['build'] != '7E18' or contract.get('build') != profile['build'] or \
            contract.get('kernel_sha256') != profile['kernel_sha256'] or \
            contract.get('version') != 1 or \
            contract.get('policy') != 'stock-userland-kernel-jpeg-iosurface' or \
            contract.get('apple_userland_words_modified') != 0 or \
            set(contract.get('symbols',{})) != SYMBOLS or \
            set(contract.get('hooks',{})) != set(HOOKS):
        raise ValueError('Kernel JPEG requires the exact clean 7E18 contract')
    table = contract['method_table']
    address = int(table['address'],16)
    if table['bytes'] != 96 or address % 4 or not 0xc0000000 <= address < 0xe0000000:
        raise ValueError('Invalid kernel JPEG method table')
    raw = read(address,96)
    if len(raw) != 96 or hashlib.sha256(raw).hexdigest() != table['sha256']:
        raise ValueError('Kernel JPEG method table differs')
    records = list(contract['symbols'].items())
    for i,name in enumerate(HOOKS):
        hook = contract['hooks'][name]
        if int(hook['address'],16) != address+i*24+4 or \
                raw[i*24:i*24+4] != bytes(4) or raw[i*24+8:i*24+12] != bytes(4):
            raise ValueError('Invalid kernel JPEG method layout')
        fields = (3,40,40) if i % 2 else (0,0,0)
        if raw[i*24+12:i*24+24] != b''.join(x.to_bytes(4,'little') for x in fields) or \
                raw[i*24+4:i*24+8] != int(hook['original']['address'],16).to_bytes(4,'little'):
            raise ValueError('Kernel JPEG method signature differs')
        records.append((name,hook['original']))
    for name,record in records:
        a = int(record['address'],16)
        state = record['state']
        if not 0xc0000000 <= a < 0xe0000000 or record['prefix_bytes'] != 16 or \
                not re.fullmatch(r'[0-9a-f]{64}',record['prefix_sha256']) or \
                (state == 'thumb' and not a & 1) or \
                (state in ('arm','data') and a % 4) or \
                state not in ('thumb','arm','data') or \
                (name.endswith('_vtable') != (state == 'data')):
            raise ValueError('Invalid kernel JPEG symbol: '+name)
        prefix = read(a & ~1,16)
        if len(prefix) != 16 or hashlib.sha256(prefix).hexdigest() != record['prefix_sha256']:
            raise ValueError('Kernel JPEG prefix differs: '+name)
    if contract['layout'] != dict(loop_offset=0x54,root_offset=0x6c,client_offset=0x7c,
            semaphore_offset=0x84,object_bytes=0x88,request_bytes=40,output_length_word=6):
        raise ValueError('Kernel JPEG object layout differs')
    return contract

def emit_kernel_jpeg_header(contract):
    lines = ['/* Generated exact-kernel ABI. Numeric facts only. */']
    lines += [f'#define AHV_JPEG_{name.upper()} {record["address"]}u'
              for name,record in sorted(contract['symbols'].items())]
    lines += [f'#define AHV_JPEG_{name.upper()} {value:#x}u'
              for name,value in sorted(contract['layout'].items())]
    for name,hook in sorted(contract['hooks'].items()):
        lines += [f'#define AHV_JPEG_{name.upper()}_HOOK {hook["address"]}u',
                  f'#define AHV_JPEG_{name.upper()}_ORIGINAL {hook["original"]["address"]}u']
    return '\n'.join(lines)+'\n'
