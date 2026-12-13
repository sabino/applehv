#!/usr/bin/env python3
"""Synthetic textured quad through QEMU's S5LBox CPU-renderer adapter.

Protocol reference: S5LBox 6f203ba5, MIT, core/src/soc/mbx.c.
This fixture constructs its own geometry, mappings and texture; no Apple assets.
"""
import argparse
import json
from pathlib import Path
import struct

from check_qemu_lcd import check


def render_checks(command, read, write, qmp):
    base = 0x3b000000
    table = 0x08012000
    region, obj, source, target = 0x3000, 0x5000, 0x9000, 0xb000
    region_pa, object_pa, source_pa, target_pa = 0x08030000, 0x08050000, 0x08070000, 0x08090000
    left, top, width, height = 11, 9, 8, 8
    color = 0xff6ba42d
    observed = []
    f32 = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]

    def reg(offset, value):
        write(base + offset, value)

    for gpu, physical in [(region, region_pa), (obj, object_pa), (source, source_pa)]:
        write(table + (gpu >> 12) * 4, physical)
    for index in range(6):
        write(table + ((target >> 12) + index) * 4, target_pa + index * 4096)
    reg(0x1000, table)
    reg(0x1020, 1)
    for offset, value in {0x824:0x4000, 0x828:0x21, 0x82c:0x23,
                          0x838:1, 0x83c:0x20000}.items():
        reg(offset, value)
    reg(0x6d8, 0x09000000)
    reg(0x134, 0x7ff)
    reg(0x130, 0x4c)
    # Two ordered boundary objects followed by our compact textured quad.
    for offset, value in {0x68:0x60200020, 0x6c:0x6020002d,
                          0x70:0x61200040, 0x74:0xf0000000,
                          0x80:0x22206f80, 0x88:0x45800000,
                          0x94:0x45800000, 0x98:0x45800000,
                          0x9c:0x45800000, 0xb4:0x22207f80}.items():
        write(object_pa + offset, value)
    bounds = [left, top+height, left, top, left+width, top+height, left+width, top]
    for i, value in enumerate(bounds):
        write(object_pa + 0xb8 + i * 4, f32(value))
    record = [0] * 33
    record[:5] = [0xe0000000, 0xa0018001, 0x8e000000 | (source >> 7),
                  0xa6887610, 0x22220e80]
    coords = [left, top, left+width, top, left, top+height, left+width, top+height]
    record[5:13] = map(f32, coords)
    record[17:21] = [f32(1)] * 4
    for vertex, uv in enumerate([(0,0),(.9375,0),(0,.9375),(.9375,.9375)]):
        record[21+vertex*3:24+vertex*3] = [0xff000000, f32(uv[0]), f32(uv[1])]
    for i, word in enumerate(record):
        write(object_pa + 0x100 + i * 4, word)
    for i, code in enumerate([1, 2, 0x101, 0x80000102]):
        write(region_pa + i * 8, code)
        write(region_pa + i * 8 + 4, obj + 0x68)
    for i in range(64):
        write(source_pa + i * 4, color)
    for offset, value in {0x608:region, 0x60c:obj, 0x61c:0x20007,
                          0x650:6, 0x654:0x00180008, 0x658:0x00200000,
                          0x65c:target, 0x660:320}.items():
        reg(offset, value)

    def clear():
        command(f'memset {target_pa:#x} 0x6000 0x77')
        reg(0x134, 0x7ff)

    def expect(phase, success):
        expected = bytearray(b'\x77' * 0x6000)
        if success:
            for y in range(top, top+height):
                for x in range(left, left+width):
                    index = y * 1280 + x * 4
                    expected[index:index+4] = color.to_bytes(4, 'little')
        actual = bytes.fromhex(command(f'read {target_pa:#x} 0x6000')[0][2:])
        status = read(base + 0x12c)
        irq = bool(read(0x38e00008) & (1 << 12))
        if actual != expected or status != (0x4c if success else 0) or irq != success:
            changed = sum(a != b for a,b in zip(actual,expected))
            raise RuntimeError(f'{phase}: pixel-byte mismatches={changed}, status={status:#x}, irq={irq}')
        observed.append({'phase':phase, 'pixels_checked':len(actual)//4,
                         'status':status, 'irq':irq})

    clear()
    reg(0x680, 1)
    expect('cpu-textured-quad', True)
    counter = qmp('qom-get', {'path':'/machine/mbx','property':'rendered-pixels'})
    if counter.get('return') != 64:
        raise RuntimeError(f'Unexpected rendered pixel counter: {counter}')
    clear()
    write(object_pa + 0x10c, 0x12345678)
    reg(0x680, 1)
    expect('unknown-shader-no-pixels-or-event', False)
    write(object_pa + 0x10c, record[3])
    write(table + (source >> 12)*4, 0x38900000)
    reg(0x680, 1)
    expect('mmio-texture-rejected', False)
    write(table + (source >> 12)*4, source_pa)
    write(table + ((target >> 12)+5)*4, 0)
    reg(0x680, 1)
    expect('late-unmapped-target-no-partial-write', False)
    qmp('system_reset')
    counter = qmp('qom-get', {'path':'/machine/mbx','property':'rendered-pixels'})
    if counter.get('return') != 0:
        raise RuntimeError('Render counters survived reset')
    return observed


def clip_rounding_checks(command, read, write, qmp):
    """Synthetic perspective sprite at the 1.1.4 half-pixel tile edge."""
    base = 0x3b000000
    table = 0x08012000
    region, obj, source, target = 0x3000, 0x5000, 0x9000, 0xb000
    region_pa, obj_pa = 0x08030000, 0x08050000
    source_pa, target_pa = 0x08070000, 0x08090000
    color = 0xff204060
    f32 = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]
    observations = []

    def reg(offset, value):
        write(base + offset, value)

    for gpu, physical in ((region, region_pa), (obj, obj_pa),
                          (source, source_pa)):
        write(table + (gpu >> 12) * 4, physical)
    for page in range(150):
        write(table + (target >> 12) * 4 + page * 4,
              target_pa + page * 4096)
    reg(0x1000, table)
    reg(0x1020, 1)
    for offset, value in {0x824:0x4000, 0x828:0x21, 0x82c:0x23,
                          0x838:1, 0x83c:0x20000}.items():
        reg(offset, value)
    reg(0x6d8, 0x09000000)
    reg(0x134, 0x7ff)
    reg(0x130, 0x4c)

    background = [0xe0000000, 0xa7718000,
                  0x0e500000 | (target >> 7), 0xd6887610,
                  0x22220e80, 0, 0, 0x45000000, 0, 0,
                  0x45000000] + [0x3f800000] * 6 + [0] * 4 + \
                 [0x40000000, 0, 0, 0, 0x40000000]
    if len(background) != 26:
        raise RuntimeError('Invalid synthetic background')
    for i, word in enumerate(background):
        write(obj_pa + i * 4, word)
    for i, word in enumerate((0x60200020, 0x6020002d,
                              0x61a0007c, 0xf0000000)):
        write(obj_pa + 0x68 + i * 4, word)
    for offset, word in {0x80:0x22206f80, 0x88:0x45800000,
                         0x94:0x45800000, 0x98:0x45800000,
                         0x9c:0x45800000, 0xb4:0x22207f80}.items():
        write(obj_pa + offset, word)
    bounds = (16, 192, 16, 175, 32, 192, 32, 175)
    for i, value in enumerate(bounds):
        write(obj_pa + 0xb8 + i * 4, f32(value))

    x0, x1 = 16.0, 32.0
    y0 = 175.52  # Original synthetic edge in the same rounding interval.
    y1 = y0 + 16.0
    vertices = ((x0,y0), (x1,y0), (x0,y1), (x1,y1))
    uv = ((0.0,0.0), (0.96875,0.0),
          (0.0,0.96875), (0.96875,0.96875))
    quad = [0] * 44
    quad[:8] = [0xe0000000, 0xa1118000,
                0x8e040000 | (source >> 7), 0xcd206c40,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xae504ea0, 0x22250e80]
    for vertex, ((x,y), (u,v)) in enumerate(zip(vertices, uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0xff000000, f32(u), f32(v), f32(x / 1024.0), f32(y / 1024.0)]
    quad[20:24] = [f32(1.0)] * 4
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, tile in enumerate((0x0b02, 0x80000b03)):
        write(region_pa + i * 8, tile)
        write(region_pa + i * 8 + 4, obj + 0x68)
    command(f'memset {target_pa:#x} 0x96000 0')
    for i in range(16 * 16):
        write(source_pa + i * 4, color)
    for offset, value in {0x608:region, 0x60c:obj, 0x61c:0x20007,
                          0x650:6, 0x654:(32 << 16) | 16,
                          0x658:(192 << 16) | 176,
                          0x65c:target, 0x660:320}.items():
        reg(offset, value)

    pixel = target_pa + 176 * 1280 + 16 * 4
    reg(0x658, (192 << 16) | 144)
    reg(0x680, 1)
    if read(base + 0x12c) or read(pixel):
        raise RuntimeError('Unrelated clip completed or changed pixels')
    observations.append({'phase':'unrelated-clip-rejected'})

    reg(0x658, (192 << 16) | 176)
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or read(pixel) != color or \
       read(target_pa + 175 * 1280 + 16 * 4) != 0 or \
       read(target_pa + 176 * 1280 + 32 * 4) != 0:
        raise RuntimeError('Half-pixel clip did not render bounded pixels')
    observations.append({'phase':'half-pixel-perspective-clip',
                         'status':0x4c, 'sample':color})

    # A settings-page transition can move this same validated sprite just
    # beyond the right edge. The producer then submits an empty 320..320
    # X clip and waits for completion, although no pixel centre is covered.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    outside_x = 319.9947814941406
    for vertex, ((_, y), (u, v)) in enumerate(zip(vertices, uv)):
        x = outside_x + (16.0 if vertex & 1 else 0.0)
        quad[8 + vertex * 2] = f32(x)
        quad[24 + vertex * 5 + 3] = f32(x / 1024.0)
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, value in enumerate((319, 192, 319, 175,
                               320, 192, 320, 175)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    reg(0x658, (192 << 16) | 160)
    reg(0x654, (320 << 16) | 312)
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 176 * 1280 + 319 * 4):
        raise RuntimeError('Mismatched empty clip completed or changed pixels')
    observations.append({'phase':'mismatched-empty-clip-rejected'})

    reg(0x654, (320 << 16) | 320)
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       read(target_pa + 176 * 1280 + 319 * 4):
        raise RuntimeError('Fully clipped sprite did not complete as a no-op')
    observations.append({'phase':'empty-edge-clip-completes-without-pixels',
                         'status':0x4c})

    # The measured scaled perspective form uses the same half-pixel guard on
    # the far edge of a 320x20 source, minified to the Settings icon size.
    wide_source = 0x200000
    for page in range(10):
        write(table + ((wide_source >> 12) + page) * 4,
              source_pa + page * 4096)
    command(f'memset {source_pa:#x} 0xa000 0xff')
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    scaled_vertices = ((52.66132354736328, 83.08123016357422),
                       (267.33868408203125, 83.08123016357422),
                       (52.66132354736328, 96.49856567382812),
                       (267.33868408203125, 96.49856567382812))
    scaled_uv = ((.5 / 512, .5 / 32), (319.5 / 512, .5 / 32),
                 (.5 / 512, 19.5 / 32), (319.5 / 512, 19.5 / 32))
    quad[:8] = [0xe0000000, 0xa6218000,
                0x8e500000 | (wide_source >> 7), 0xd6887610,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xa3104620, 0x22250e80]
    for vertex, ((x, y), (u, v)) in enumerate(zip(scaled_vertices, scaled_uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0x79000000, f32(u), f32(v), f32(x / 1024), f32(y / 1024)]
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, value in enumerate((52, 97, 52, 83, 268, 97, 268, 83)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for i, x in enumerate(range(6, 34)):
        code = (5 << 8) | x
        if i == 27:
            code |= 0x80000000
        write(region_pa + i * 8, code)
        write(region_pa + i * 8 + 4, obj + 0x68)
    reg(0x654, (272 << 16) | 48)
    reg(0x658, (128 << 16) | 80)
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 90 * 1280 + 100 * 4):
        raise RuntimeError('Unrelated scaled-sprite clip completed')
    observations.append({'phase':'unrelated-scaled-clip-rejected'})

    reg(0x658, (96 << 16) | 80)
    reg(0x680, 1)
    scaled_status = read(base + 0x12c)
    scaled_middle = read(target_pa + 90 * 1280 + 100 * 4)
    scaled_outside = read(target_pa + 90 * 1280 + 48 * 4)
    if scaled_status != 0x4c or not scaled_middle or scaled_outside:
        raise RuntimeError('Scaled half-pixel clip did not render bounded pixels: '
                           f'{scaled_status:#x}/{scaled_middle:#x}/{scaled_outside:#x}')
    observations.append({'phase':'scaled-half-pixel-perspective-clip',
                         'status':0x4c})

    # Calculator's outgoing transition samples a single half-texel column
    # over the full-width sprite. A zero-width U interval at a different
    # coordinate is still unsupported and must not complete.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    quad[:8] = [0xe0000000, 0xa0418001,
                0x8e000000 | (source >> 7), 0xcd206c40,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xae504ea0, 0x22250e80]
    column_vertices = ((0, 20), (320, 20), (0, 109), (320, 109))
    column_uv = ((.0625, 0), (.0625, 0),
                 (.0625, 89 / 128), (.0625, 89 / 128))
    for vertex, ((x, y), (u, v)) in enumerate(zip(column_vertices, column_uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0xff000000, f32(u), f32(v), f32(x / 1024), f32(y / 1024)]
    for i, value in enumerate((0, 109, 0, 20, 320, 109, 320, 20)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i in range(240):
        y, x = divmod(i, 40)
        code = ((y + 1) << 8) | x
        if i == 239:
            code |= 0x80000000
        write(region_pa + i * 8, code)
        write(region_pa + i * 8 + 4, obj + 0x68)
    reg(0x654, 320 << 16)
    reg(0x658, (112 << 16) | 16)
    for vertex in range(4):
        write(obj_pa + 0x1f0 + (25 + vertex * 5) * 4, f32(0))
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 50 * 1280 + 100 * 4):
        raise RuntimeError('Unmeasured constant-U column completed')
    observations.append({'phase':'unmeasured-constant-column-rejected'})

    for vertex in range(4):
        write(obj_pa + 0x1f0 + (25 + vertex * 5) * 4, f32(.0625))
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 50 * 1280 + 100 * 4) or \
       read(target_pa + 19 * 1280 + 100 * 4):
        raise RuntimeError('Constant half-texel column did not render')
    observations.append({'phase':'constant-half-texel-column',
                         'status':0x4c})

    # Safari's compact copy uses the same constant-U operation with a direct
    # sampler and a taller texture. The source allocation spans two pages.
    write(table + ((source >> 12) + 1) * 4, source_pa + 4096)
    command(f'memset {source_pa:#x} 0x2000 0xff')
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    write(obj_pa + 0x70, 0x6120003a)
    compact = [0] * 33
    compact[:5] = [0xe0000000, 0xa0518001,
                   0x8e000000 | (source >> 7), 0xa6887610,
                   0x22220e80]
    compact[5:13] = list(map(f32, (0, 40, 320, 40, 0, 79, 320, 79)))
    compact[17:21] = [f32(1)] * 4
    for vertex, (u, v) in enumerate(((.5 / 8, .5 / 256),
                                     (.5 / 8, .5 / 256),
                                     (.5 / 8, 221.5 / 256),
                                     (.5 / 8, 221.5 / 256))):
        compact[21 + vertex * 3:24 + vertex * 3] = [
            0xff000000, f32(u), f32(v)]
    for i, word in enumerate(compact):
        write(obj_pa + 0xe8 + i * 4, word)
    for i, value in enumerate((0, 79, 0, 40, 320, 79, 320, 40)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for i in range(120):
        y, x = divmod(i, 40)
        code = ((y + 2) << 8) | x
        if i == 119:
            code |= 0x80000000
        write(region_pa + i * 8, code)
        write(region_pa + i * 8 + 4, obj + 0x68)
    reg(0x658, (80 << 16) | 32)
    for vertex in range(4):
        write(obj_pa + 0xe8 + (22 + vertex * 3) * 4, f32(0))
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 60 * 1280 + 100 * 4):
        raise RuntimeError('Unmeasured compact constant column completed')
    observations.append({'phase':'unmeasured-compact-column-rejected'})

    for vertex in range(4):
        write(obj_pa + 0xe8 + (22 + vertex * 3) * 4, f32(.5 / 8))
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 60 * 1280 + 100 * 4) or \
       read(target_pa + 39 * 1280 + 100 * 4):
        raise RuntimeError('Compact constant half-texel column did not render')
    observations.append({'phase':'compact-constant-half-texel-column',
                         'status':0x4c})

    # A later compact direct copy ends at y=80.485. The producer's half-
    # pixel guard keeps the bottom at tile edge 80; the earlier guard would
    # extend it to 96. Geometry and the complete tile list still constrain it.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    compact_bottom = 80.48541259765625
    for index in (10, 12):
        write(obj_pa + 0xe8 + index * 4, f32(compact_bottom))
    for index in (1, 5):
        write(obj_pa + 0xb8 + index * 4, f32(81))
    reg(0x658, (112 << 16) | 32)
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 60 * 1280 + 100 * 4):
        raise RuntimeError('Unrelated compact half-pixel clip completed')
    observations.append({'phase':'unrelated-compact-half-pixel-clip-rejected'})

    reg(0x658, (80 << 16) | 32)
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 60 * 1280 + 100 * 4) or \
       read(target_pa + 80 * 1280 + 100 * 4):
        raise RuntimeError('Compact half-pixel clip did not render')
    observations.append({'phase':'compact-half-pixel-clip', 'status':0x4c})

    # The corresponding one-dimensional row sample holds V at a half-texel
    # centre while U covers the source width. It appears during Safari's
    # transition and must render only its one covered destination row.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    write(obj_pa + 0x70, 0x61a0007c)
    y0, y1 = 354.89923095703125, 355.89923095703125
    row_vertices = ((0, y0), (320, y0), (0, y1), (320, y1))
    row_uv = ((0, .5 / 8), (320 / 512, .5 / 8),
              (0, .5 / 8), (320 / 512, .5 / 8))
    quad[:8] = [0xe0000000, 0xa6018000,
                0x8e500000 | (wide_source >> 7), 0xcd206c40,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xae504ea0, 0x22250e80]
    for vertex, ((x, y), (u, v)) in enumerate(zip(row_vertices, row_uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0xff000000, f32(u), f32(v), f32(x / 1024), f32(y / 1024)]
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, value in enumerate((0, 356, 0, 354, 320, 356, 320, 354)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for x in range(40):
        code = (22 << 8) | x
        if x == 39:
            code |= 0x80000000
        write(region_pa + x * 8, code)
        write(region_pa + x * 8 + 4, obj + 0x68)
    reg(0x658, (368 << 16) | 352)
    for vertex in range(4):
        write(obj_pa + 0x1f0 + (26 + vertex * 5) * 4, f32(0))
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 355 * 1280 + 100 * 4):
        raise RuntimeError('Unmeasured constant-V row completed')
    observations.append({'phase':'unmeasured-constant-row-rejected'})

    for vertex in range(4):
        write(obj_pa + 0x1f0 + (26 + vertex * 5) * 4, f32(.5 / 8))
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 355 * 1280 + 100 * 4) or \
       read(target_pa + 354 * 1280 + 100 * 4):
        raise RuntimeError('Constant half-texel row did not render')
    observations.append({'phase':'constant-half-texel-row', 'status':0x4c})

    # The address-bar transition reduces a 290x31 modulated source only in X.
    # A vertical stretch beside that reduction is a different transform.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    x0, x1 = 44.52970886230469, 275.47027587890625
    y0, y1 = 42.05031967163086, 73.05032348632812
    strip_vertices = ((x0, y0), (x1, y0), (x0, y1), (x1, y1))
    strip_uv = ((.5 / 512, .5 / 32), (289.5 / 512, .5 / 32),
                (.5 / 512, 30.5 / 32), (289.5 / 512, 30.5 / 32))
    quad[:8] = [0xe0000000, 0xa6218001,
                0x8e480000 | (wide_source >> 7), 0xcd206c40,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xae504ea0, 0x22250e80]
    for vertex, ((x, y), (u, v)) in enumerate(zip(strip_vertices, strip_uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0x04000000, f32(u), f32(v), f32(x / 1024), f32(y / 1024)]
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, value in enumerate((44, 74, 44, 42, 276, 74, 276, 42)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for i in range(90):
        y, x = divmod(i, 30)
        code = ((y + 2) << 8) | (x + 5)
        if i == 89:
            code |= 0x80000000
        write(region_pa + i * 8, code)
        write(region_pa + i * 8 + 4, obj + 0x68)
    reg(0x654, (280 << 16) | 40)
    reg(0x658, (80 << 16) | 32)
    for index, normalized_index in ((13, 38), (15, 43)):
        write(obj_pa + 0x1f0 + index * 4, f32(y1 + 2))
        write(obj_pa + 0x1f0 + normalized_index * 4, f32((y1 + 2) / 1024))
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 50 * 1280 + 100 * 4):
        raise RuntimeError('Mixed-axis modulated transform completed')
    observations.append({'phase':'mixed-axis-modulated-transform-rejected'})

    for index, normalized_index in ((13, 38), (15, 43)):
        write(obj_pa + 0x1f0 + index * 4, f32(y1))
        write(obj_pa + 0x1f0 + normalized_index * 4, f32(y1 / 1024))
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 50 * 1280 + 100 * 4) or \
       read(target_pa + 50 * 1280 + 40 * 4):
        raise RuntimeError('Modulated horizontal minification did not render')
    observations.append({'phase':'modulated-horizontal-minification',
                         'status':0x4c})

    # The alternate filtered sampler also emits a genuine 1:1 copy. It is
    # still clipped, sampled and blended through the same bounded path.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    y0, y1 = 45.10137939453125, 47.10137939453125
    unity_vertices = ((0, y0), (320, y0), (0, y1), (320, y1))
    unity_uv = ((0, .5 / 8), (320 / 512, .5 / 8),
                (0, 1.5 / 8), (320 / 512, 1.5 / 8))
    quad[:8] = [0xe0000000, 0xa6018000,
                0x8e500000 | (wide_source >> 7), 0xd6887610,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xa3104620, 0x22250e80]
    for vertex, ((x, y), (u, v)) in enumerate(zip(unity_vertices, unity_uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0x30000000, f32(u), f32(v), f32(x / 1024), f32(y / 1024)]
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, value in enumerate((0, 48, 0, 45, 320, 48, 320, 45)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for x in range(40):
        code = (2 << 8) | x
        if x == 39:
            code |= 0x80000000
        write(region_pa + x * 8, code)
        write(region_pa + x * 8 + 4, obj + 0x68)
    reg(0x654, 320 << 16)
    reg(0x658, (48 << 16) | 32)
    for index, normalized_index in ((13, 38), (15, 43)):
        write(obj_pa + 0x1f0 + index * 4, f32(y1 + 2))
        write(obj_pa + 0x1f0 + normalized_index * 4, f32((y1 + 2) / 1024))
    reg(0x680, 1)
    if read(base + 0x12c) or read(target_pa + 46 * 1280 + 100 * 4):
        raise RuntimeError('Unmeasured alternate-sampler stretch completed')
    observations.append({'phase':'alternate-sampler-stretch-rejected'})

    for index, normalized_index in ((13, 38), (15, 43)):
        write(obj_pa + 0x1f0 + index * 4, f32(y1))
        write(obj_pa + 0x1f0 + normalized_index * 4, f32(y1 / 1024))
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 46 * 1280 + 100 * 4) or \
       read(target_pa + 44 * 1280 + 100 * 4):
        raise RuntimeError('Alternate filtered unity sprite did not render')
    observations.append({'phase':'alternate-filtered-unity-sprite',
                         'status':0x4c})

    # A later address-bar animation widens a 230x31 modulated strip only in X.
    command(f'memset {target_pa:#x} 0x96000 0')
    reg(0x134, 0x7ff)
    x0, x1 = 30.305404663085938, 289.694580078125
    y0, y1 = 55.69459533691406, 86.69459533691406
    wide_vertices = ((x0, y0), (x1, y0), (x0, y1), (x1, y1))
    wide_uv = ((.5 / 256, .5 / 32), (229.5 / 256, .5 / 32),
               (.5 / 256, 30.5 / 32), (229.5 / 256, 30.5 / 32))
    quad[:8] = [0xe0000000, 0xa5218001,
                0x8e380000 | (wide_source >> 7), 0xcd206c40,
                0xa7718000, 0x0e500000 | (target >> 7),
                0xae504ea0, 0x22250e80]
    for vertex, ((x, y), (u, v)) in enumerate(zip(wide_vertices, wide_uv)):
        quad[8 + vertex * 2:10 + vertex * 2] = [f32(x), f32(y)]
        quad[24 + vertex * 5:29 + vertex * 5] = [
            0xff000000, f32(u), f32(v), f32(x / 1024), f32(y / 1024)]
    for i, word in enumerate(quad):
        write(obj_pa + 0x1f0 + i * 4, word)
    for i, value in enumerate((30, 87, 30, 55, 290, 87, 290, 55)):
        write(obj_pa + 0xb8 + i * 4, f32(value))
    for i in range(102):
        y, x = divmod(i, 34)
        code = ((y + 3) << 8) | (x + 3)
        if i == 101:
            code |= 0x80000000
        write(region_pa + i * 8, code)
        write(region_pa + i * 8 + 4, obj + 0x68)
    reg(0x654, (296 << 16) | 24)
    reg(0x658, (96 << 16) | 48)
    reg(0x680, 1)
    if read(base + 0x12c) != 0x4c or \
       not read(target_pa + 70 * 1280 + 100 * 4) or \
       read(target_pa + 70 * 1280 + 24 * 4):
        raise RuntimeError('Modulated horizontal magnification did not render')
    observations.append({'phase':'modulated-horizontal-magnification',
                         'status':0x4c})
    return observations


def all_checks(command, read, write, qmp):
    return (render_checks(command, read, write, qmp) +
            clip_rounding_checks(command, read, write, qmp))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('qemu', type=Path)
    args = parser.parse_args()
    print(json.dumps(check(args.qemu.resolve(strict=True), all_checks), indent=2))
