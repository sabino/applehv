"""Build an unpublished original sensor object; no device/image/staging access."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess

from applehv.sensor_bindings import TABLE, emit_sensor_header, select_sensor_bindings

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'platform/native/pinephone-xnu-sensors'
SOURCES = ('a64_twi1.c', 'mpu6050.c', 'accel_lifecycle.c',
           'sensor_native.c', 'sensor_mem.c')
HEADERS = ('a64_twi1.h', 'mpu6050.h', 'accel_lifecycle.h',
           'sensor_native.h', 'sensor_bus.h')
DIAGNOSTIC_SOURCES = ('a64_twi1.c', 'mpu6050.c', 'mpu_diagnostic.c',
                      'sensor_diagnostic_native.c', 'sensor_mem.c')
DIAGNOSTIC_HEADERS = ('a64_twi1.h', 'mpu6050.h', 'mpu_diagnostic.h',
                      'sensor_diagnostic_native.h', 'sensor_native.h', 'sensor_bus.h')
POLL_SOURCES = DIAGNOSTIC_SOURCES + ('diagnostic_poll.c', 'sensor_poll_native.c')
POLL_HEADERS = DIAGNOSTIC_HEADERS + ('diagnostic_poll.h', 'sensor_poll_native.h')
COMPONENTS = {
    'stock-hid': (SOURCES, HEADERS, 'sensors.o'),
    'diagnostic': (DIAGNOSTIC_SOURCES, DIAGNOSTIC_HEADERS, 'sensor-diagnostic.o'),
    'diagnostic-poll': (POLL_SOURCES, POLL_HEADERS, 'sensor-diagnostic-poll.o'),
}


def _reader(blob):
    if len(blob) < 28 or struct.unpack_from('<II', blob) != (0xfeedface, 12):
        raise ValueError('Sensor ABI requires the original ARM Mach-O kernel')
    count, command_bytes = struct.unpack_from('<II', blob, 16)
    if count > 4096 or command_bytes > len(blob) - 28:
        raise ValueError('Invalid kernel load commands')
    end = 28 + command_bytes
    position = 28
    segments = []
    for _ in range(count):
        if position + 8 > end:
            raise ValueError('Truncated kernel load command')
        command, size = struct.unpack_from('<II', blob, position)
        if size < 8 or size > end - position:
            raise ValueError('Invalid kernel load command size')
        if command == 1:
            if size < 56:
                raise ValueError('Truncated kernel segment')
            address, memory_bytes, offset, file_bytes = struct.unpack_from(
                '<IIII', blob, position + 24)
            if file_bytes > memory_bytes or offset + file_bytes > len(blob):
                raise ValueError('Invalid kernel segment bytes')
            segments.append((address, offset, file_bytes))
        position += size
    if position != end:
        raise ValueError('Kernel command size differs')

    def read(address, length):
        if length <= 0:
            raise ValueError('Invalid virtual read length')
        matching = [(base, offset, size) for base, offset, size in segments
                    if base <= address and address + length <= base + size]
        if len(matching) != 1:
            raise ValueError(f'Unmapped/ambiguous kernel range: {address:#x}')
        base, offset, _ = matching[0]
        return blob[offset + address - base:offset + address - base + length]
    return read


def build_sensor_candidate(original_kernel, output, compiler='clang',
                           linker='ld.lld', nm='llvm-nm', *, component='stock-hid'):
    if component not in COMPONENTS:
        raise ValueError('Unknown sensor component')
    sources, headers, module_name = COMPONENTS[component]
    original_kernel, output = Path(original_kernel), Path(output)
    blob = original_kernel.read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    profile = select_sensor_bindings(digest, '7E18')
    header = emit_sensor_header(profile, _reader(blob))
    tools = {name: shutil.which(value) for name, value in (
        ('compiler', compiler), ('linker', linker), ('nm', nm))}
    if component == 'diagnostic-poll':
        tools['size'] = shutil.which('llvm-size')
    if not all(tools.values()):
        raise RuntimeError('clang, ld.lld, llvm-nm and the selected component footprint tool are required')
    output.mkdir(parents=True, exist_ok=False)
    (output / 'sensor_abi.h').write_text(header)
    flags = ['--target=armv8a-none-eabi', '-mcpu=cortex-a53', '-marm',
             '-mfloat-abi=soft', '-mfpu=none', '-ffixed-r9', '-ffreestanding',
             '-fno-builtin', '-fno-stack-protector', '-fno-pic',
             '-fno-unwind-tables', '-Os', '-Wall', '-Wextra', '-Werror',
             '-I', str(SOURCE), '-I', str(output)]
    objects = []
    for name in sources:
        target = output / (name + '.o')
        subprocess.run([tools['compiler'], *flags, '-c', str(SOURCE / name),
                        '-o', str(target)], check=True, capture_output=True, text=True)
        objects.append(target)
    module = output / module_name
    subprocess.run([tools['linker'], '-r', *map(str, objects), '-o', str(module)],
                   check=True, capture_output=True, text=True)
    undefined = subprocess.run([tools['nm'], '--undefined-only', str(module)],
                               check=True, capture_output=True, text=True).stdout
    if undefined.strip():
        raise RuntimeError('Freestanding sensor candidate has undefined symbols: ' + undefined)
    defined = subprocess.run([tools['nm'], '--defined-only', '--format=posix', str(module)],
                             check=True, capture_output=True, text=True).stdout
    exports = {}
    for line in defined.splitlines():
        fields = line.split()
        if len(fields) >= 3 and fields[0].startswith('ahv_sensor_') and fields[1] == 'T':
            exports[fields[0]] = dict(text_offset=f'0x{int(fields[2], 16):08x}')
    versions = {name: subprocess.run([path, '--version'], check=True,
                                    capture_output=True, text=True).stdout.splitlines()[0]
                for name, path in tools.items()}
    source_hashes = {name: hashlib.sha256((SOURCE / name).read_bytes()).hexdigest()
                    for name in sources + headers}
    artifacts = {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
                 for path in (*objects, module, output / 'sensor_abi.h')}
    receipt = dict(schema_version=1, kind='original-unpublished-sensor-object',
                   build='7E18', component=component, kernel_sha256=digest, tools=versions, flags=flags,
                   sources=source_hashes, binding_sha256=hashlib.sha256(TABLE.read_bytes()).hexdigest(),
                   artifacts=artifacts, module_bytes=module.stat().st_size,
                   undefined_symbols=[], exports=exports,
                   export_offsets_are_relocatable_not_runtime_addresses=True,
                   native_publication_enabled=False, hardware_executed=False,
                   installed=False, missing_boundaries=profile['missing_boundaries'])
    if component == 'diagnostic-poll':
        size = subprocess.run([tools['size'], str(module)], check=True,
                              capture_output=True, text=True).stdout.splitlines()[-1].split()
        text, data, bss = map(int, size[:3])
        receipt.update(continuous_sampling_requires_explicit_start=True,
                       automatic_timer_created=False, automatic_reboot_enabled=False,
                       runtime_watchdog_enabled=False, parent_owns_callback_cancel_join=True,
                       poll_period_ticks=2400000, counter_hz=24000000,
                       poll_report_abi_version=1, poll_report_bytes=136,
                       poll_report_diagnostic_offset=64, diagnostic_report_bytes=72,
                       acceleration_bytes=24, acceleration_timestamp_offset=16,
                       module_sections=dict(text_and_rodata_bytes=text, data_bytes=data,
                                            bss_bytes=bss, allocated_bytes=text+data+bss))
    (output / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return receipt
