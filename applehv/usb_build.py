"""Build original unpublished USB code; no image/device/staging writes."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from applehv.sensor_build import _reader
from applehv.usb_bindings import TABLE, emit_usb_header, select_usb_bindings

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-usb'
SOURCES = ('transfers.c', 'lifecycle.c', 'native_probe.c', 'musb_observe.c',
           'clock_lease.c', 'clock_native.c', 'native_controller.c',
           'native_publication.c', 'phy_lease.c', 'phy_native.c', 'musb_pio.c',
           'native_transport.c', 'native_timer.c', 'phy_serial.c', 'usb_mem.c')
HEADERS = ('transfers.h', 'lifecycle.h', 'native_probe.h', 'clock_lease.h',
           'clock_native.h', 'native_controller.h', 'native_publication.h',
           'phy_lease.h', 'phy_native.h', 'musb_pio.h', 'native_transport.h',
           'native_timer.h', 'phy_serial.h', 'stock_status.h')


def build_usb_candidate(original_kernel, output, compiler='clang',
                        linker='ld.lld', nm='llvm-nm'):
    original_kernel, output = Path(original_kernel), Path(output)
    blob = original_kernel.read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    profile = select_usb_bindings(digest, '7E18')
    header = emit_usb_header(profile, _reader(blob))
    tool_paths = {name: shutil.which(value) for name, value in (
        ('compiler', compiler), ('linker', linker), ('nm', nm))}
    if not all(tool_paths.values()):
        raise RuntimeError('clang, ld.lld and llvm-nm are required')
    output.mkdir(parents=True, exist_ok=False)
    (output / 'usb_abi.h').write_text(header)
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic',
             '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
             '-I', str(SOURCE), '-I', str(output)]
    objects = []
    for name in SOURCES:
        target = output / (name + '.o')
        subprocess.run([tool_paths['compiler'], *flags, '-c', str(SOURCE / name),
                        '-o', str(target)], check=True, capture_output=True, text=True)
        objects.append(target)
    module = output / 'usb.o'
    subprocess.run([tool_paths['linker'], '-r', *map(str, objects), '-o', str(module)],
                   check=True, capture_output=True, text=True)
    undefined = subprocess.run([tool_paths['nm'], '--undefined-only', str(module)],
                               check=True, capture_output=True, text=True).stdout
    if undefined.strip():
        raise RuntimeError('Freestanding USB candidate has undefined symbols: ' + undefined)
    versions = {name: subprocess.run([path, '--version'], check=True,
                                    capture_output=True, text=True).stdout.splitlines()[0]
                for name, path in tool_paths.items()}
    receipt = dict(schema_version=1, kind='original-unpublished-usb-object',
                   build='7E18', kernel_sha256=digest, tools=versions, flags=flags,
                   sources={name: hashlib.sha256((SOURCE / name).read_bytes()).hexdigest()
                            for name in SOURCES + HEADERS},
                   binding_sha256=hashlib.sha256(TABLE.read_bytes()).hexdigest(),
                   artifacts={p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                              for p in (*objects, module, output / 'usb_abi.h')},
                   module_bytes=module.stat().st_size, undefined_symbols=[],
                   native_publication_enabled=False, hardware_executed=False,
                   installed=False, missing_boundaries=profile['missing_boundaries'])
    (output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return receipt
