"""Replace an original M68 camera payload without changing guest code."""
import hashlib
import struct


def arm_branch(site, target):
    distance = target - site - 8
    if target & 3 or not -(1 << 25) <= distance < (1 << 25):
        raise ValueError('Camera branch is not an aligned ARM target')
    return struct.pack('<I', 0xea000000 | ((distance >> 2) & 0xffffff))


def replace_camera_payload(audio, timer, camera, old, new):
    """Check the existing payload, probe branch and BSD cleanup pointer first.

    The caller separately pins the complete profile and rebuild provenance.
    Only our module and our two hook bindings can change here. No kernel,
    filesystem or Apple userland image is an argument to this function.
    """
    start, limit, site = 0xc06b4000, 0xc06bc000, 0xc06b2ee8
    if (not 0 < len(camera) <= limit - start or len(camera) % 4 or
            len(timer) != 65536 or
            hashlib.sha256(audio[0x4000:]).hexdigest() != old['module_sha256']):
        raise ValueError('Camera payload or accepted image extent differs')
    for report in (old, new):
        for address in (int(report['module_entry'], 16),
                        int(report['symbols']['ahv_camera_app_bsd_boot'], 16)):
            if address & 3 or not start <= address < limit:
                raise ValueError('Camera entry lies outside its ARM slot')
    if (audio[0x2ee8:0x2eec] != arm_branch(site, int(old['module_entry'], 16)) or
            struct.unpack_from('<I', timer, 0x8d68)[0] !=
            int(old['symbols']['ahv_camera_app_bsd_boot'], 16)):
        raise ValueError('Accepted camera hook binding differs')
    if hashlib.sha256(camera).hexdigest() != new['module_sha256']:
        raise ValueError('New camera payload hash differs')
    result_audio, result_timer = bytearray(audio[:0x4000]), bytearray(timer)
    result_audio[0x2ee8:0x2eec] = arm_branch(site, int(new['module_entry'], 16))
    result_audio.extend(camera)
    struct.pack_into('<I', result_timer, 0x8d68,
                     int(new['symbols']['ahv_camera_app_bsd_boot'], 16))
    return bytes(result_audio), bytes(result_timer)
