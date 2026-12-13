"""Original, opt-in identity data for the owner's exact 7E18 private profile.

The caller pins actual source hashes before building a new RAM profile. This
helper has no filesystem/device authority. Stock AppleARMPE decodes serial as
a C string; its inherited IODT rearrangement is not the selected method.
"""
import hashlib

from .device_tree import (AppleTreeNode, add_apple_child_bytes, parse_apple_tree,
                          replace_apple_property_bytes)

KERNEL_SHA256 = 'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9'
SYNTHETIC_SERIAL = 'SYN00001AHV-PINE0001'
SYNTHETIC_WIFI_MAC = bytes.fromhex('02 50 49 4e 45 01')
SYNTHETIC_BLUETOOTH_MAC = bytes.fromhex('02 50 49 4e 45 02')
SERIAL_BYTES = SYNTHETIC_SERIAL.encode('ascii').ljust(32, b'\0')
IDENTITY_NODES = (
    AppleTreeNode((('name', b'sdio\0'), ('local-mac-address', SYNTHETIC_WIFI_MAC)), ()),
    AppleTreeNode((('name', b'bluetooth\0'), ('local-mac-address', SYNTHETIC_BLUETOOTH_MAC)), ()),
)
# Measured stock 7E18 iPhone1,1 path omits absent IMEI and appends these ASCII
# strings without separators before SHA-1. This is an expected value, not proof
# that a particular live lockdownd has consumed the new registry properties.
SYNTHETIC_UDID = hashlib.sha1((SYNTHETIC_SERIAL +
    ':'.join(f'{b:02x}' for b in SYNTHETIC_WIFI_MAC) +
    ':'.join(f'{b:02x}' for b in SYNTHETIC_BLUETOOTH_MAC)).encode('ascii')).hexdigest()


def prepare_7e18_identity_tree(data, *, kernel_sha256, build, source_sha256):
    """Prepare only fresh zero-serial input or return the exact completed copy.

    kernel_sha256 must come from the preserved kernel, and source_sha256 from
    the pinned loader preimage. Model and compatible are additional guards.
    Root identity-only nubs have no reg/functions/compatible/device_type or
    claimed radio capability. Stock publication and BTReset's absent-function
    rejection are established in the accompanying exact-build research.
    """
    if (build != '7E18' or kernel_sha256 != KERNEL_SHA256 or
            not isinstance(data, bytes) or hashlib.sha256(data).hexdigest() != source_sha256):
        raise ValueError('Exact 7E18 kernel/build/source guards do not match')
    root = parse_apple_tree(data)
    try:
        if (root.property('name') != b'device-tree\0' or
                root.property('model') != b'iPhone1,1\0' or
                root.property('compatible') != b'M68AP\0iPhone1,1\0AppleARM\0'):
            raise ValueError('Exact M68AP/iPhone1,1 device-tree guards do not match')
        serial = root.property('serial-number')
    except KeyError as error:
        raise ValueError('Required device-tree identity guard is absent') from error
    if serial not in (bytes(32), SERIAL_BYTES):
        raise ValueError('Serial is neither the zero-32 preimage nor the exact synthetic value')
    found = []
    for node in root.walk():
        for key, value in node.properties:
            if key not in ('name', 'compatible', 'device_type', 'model'):
                continue
            for desired in IDENTITY_NODES:
                name = desired.property('name')[:-1]
                # Reject an existing controller/alias with this name as well
                # as bare identity duplicates. Never convert real hardware.
                matches = any(part == name or part.startswith(name + b',') or
                              part.startswith(name + b'@') for part in value.split(b'\0'))
                if matches:
                    if (key != 'name' or node not in root.children or
                            node.properties != desired.properties or node.children):
                        raise ValueError('Conflicting identity name or hardware node')
                    found.append(name)
    if len(found) != len(set(found)):
        raise ValueError('Duplicate identity nodes are ambiguous')
    if serial == SERIAL_BYTES and set(found) == {b'sdio', b'bluetooth'}:
        return data
    if serial != bytes(32) or found:
        raise ValueError('Partial identity preparation is not an admitted preimage')
    changed = replace_apple_property_bytes(data, ('device-tree',), 'serial-number', SERIAL_BYTES)
    for node in IDENTITY_NODES:
        changed = add_apple_child_bytes(changed, ('device-tree',), node)
    return changed
