#!/usr/bin/env python3
"""Select and verify original firmware inputs for a local AppleHV build."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scripts import external_source
from applehv.private_firmware import PreparationError, prepare, extract_userland


ROOT = Path(__file__).resolve().parents[1]
PROFILES = {
    'iphone-3.1.3': {
        'device': 'iPhone1,1', 'version': '3.1.3', 'build': '7E18',
        'key_page': 'Keys:SUNorthstarTwo 7E18 (iPhone1,1)',
        'dmg_member': '5.hfsx',
        'root_dmg_sha256': 'd682b5970cf883c6b41f8967d1b45563c82c7411e9a147a79d765874da7f1069',
        'root_hfs_sha256': 'c3251e7f092c939d5818e92086cb47680981cfb03731de7b55d238c942eb5e82',
        'kernel_sha256': 'f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9',
        'userland': {
            'lockdownd': {'hfs_path': '/usr/libexec/lockdownd',
                          'sha256': '8c0688628bc73cc9fa08986779cdf7107cfe011d0a15c21b2a9fcabc3e18f0be'},
            'SpringBoard': {'hfs_path': '/System/Library/CoreServices/SpringBoard.app/SpringBoard',
                            'sha256': 'b2ca875c968da1917ffe577b708c730c8e59ddfaa3c94efd5510fa57b2d1539d'},
        },
        'url': 'https://secure-appldnld.apple.com/iPhone/061-7481.20100202.4orot/iPhone1,1_3.1.3_7E18_Restore.ipsw',
        'size': 238319275,
        'sha256': 'ae27cb853cb57ba679f576400bee71ffe689ccd55763383ec8b9c6f422874e4e',
    },
    'iphone-1.1.4': {
        'device': 'iPhone1,1', 'version': '1.1.4', 'build': '4A102',
        'key_page': 'Keys:LittleBear 4A102 (iPhone1,1)',
        'dmg_member': '3.hfsx',
        'root_dmg_sha256': '0d94bcc2f75611cf77effa44d8fba43c09a97de875741dde69005d46895aae99',
        'root_hfs_sha256': '14fbd2206049e6d48a17791a92c1ddda0ff82a71638f0b9bfdb4107dcc576b90',
        'kernel_sha256': '82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f',
        'userland': {
            'lockdownd': {'hfs_path': '/usr/libexec/lockdownd',
                          'sha256': '094ab8dd92117a0fd35a84f53049c5abbf2135e082648f2baf25fd44e48c0c97'},
            'SpringBoard': {'hfs_path': '/System/Library/CoreServices/SpringBoard.app/SpringBoard',
                            'sha256': 'd78174c08b6dbdd0638b6a3e01774c13f1a2f9087176bd1c1212e14ae1fcabed'},
            'libSystem.B.dylib': {'hfs_path': '/usr/lib/libSystem.B.dylib',
                                  'sha256': '2448b6efc012a5a1f18e3079b5e1e3e4103d3693fd06ab19c9157c54c7177cd0'},
        },
        'url': 'https://secure-appldnld.apple.com/iPhone/061-4313.20080226.Sw39i/iPhone1,1_1.1.4_4A102_Restore.ipsw',
        'size': 169946442,
        'sha256': '25fa72bc07e1879646a690e49090ff376904128cfa333b606a19337d4d02b586',
    },
    'ipod-1.1.4': {
        'device': 'iPod1,1', 'version': '1.1.4', 'build': '4A102',
        'key_page': 'Keys:LittleBear 4A102 (iPod1,1)',
        'dmg_member': '3.hfsx',
        'root_dmg_sha256': 'ff37cda4f0622a8e2bbd5ce59dbce57e5d68bfea11f51d51d9a865ddc28a00d5',
        'root_hfs_sha256': '1755e3258802bcd6d12b296c3aa3102863db6c8b0d0a0aaa440cfaa445e446ee',
        'kernel_sha256': '82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f',
        'url': 'https://secure-appldnld.apple.com/iPod/SBML/osx/bundles/061-4312.20080226.Btu45/iPod1,1_1.1.4_4A102_Restore.ipsw',
        'size': 173519589,
        'sha256': '9c3808664b6aee7ca90b53fab575db0f7a57a82ec842dfd8a78c6ca3e296aa94',
    },
}
DEFAULT_PROFILE = 'iphone-3.1.3'
PROFILES['ipod-1.1.4']['userland'] = PROFILES['iphone-1.1.4']['userland']


def verify(path, profile):
    digest = hashlib.sha256()
    size = 0
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            size += len(chunk)
            digest.update(chunk)
    if size != profile['size'] or digest.hexdigest() != profile['sha256']:
        raise ValueError('firmware size or SHA-256 differs from the recorded input')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('profiles', 'plan', 'fetch', 'extract', 'userland', 'sources', 'tools'))
    parser.add_argument('--profile', choices=tuple(PROFILES), default=DEFAULT_PROFILE,
                        help='Firmware profile; defaults to the most complete physical port')
    parser.add_argument('--target', choices=('emmc', 'sd'), default='emmc')
    parser.add_argument('--work-dir', type=Path, default=ROOT / 'work' / 'public-setup')
    parser.add_argument('--ipsw', type=Path, help='Use an existing local IPSW')
    parser.add_argument('--key-source', type=Path, help='Use a locally saved MediaWiki parse JSON response')
    parser.add_argument('--aes-source', type=Path, help='Use a locally saved AES Keys parse JSON response')
    parser.add_argument('--hfsplus', type=Path,
                        help='Pinned xpwn HFS utility for private userland extraction')
    args = parser.parse_args()
    if args.action == 'profiles':
        print(json.dumps({'default': DEFAULT_PROFILE, 'profiles': [
            {'name': name, 'device': item['device'], 'version': item['version'],
             'build': item['build'], 'default': name == DEFAULT_PROFILE,
             'activation_inputs': sorted(item.get('userland', {}))}
            for name, item in PROFILES.items()]}, indent=2))
        return 0
    if args.action == 'sources':
        lock = json.loads((ROOT / 'integrations/sources.json').read_text())
        results = []
        for record in lock['sources']:
            item = external_source.source(record['name'])
            patches = external_source.checked_patches(item)
            if not item['checkout_path'].exists():
                external_source.clone(item)
            result = external_source.replay(item, patches)
            if not result['matches_recorded_tree']:
                raise ValueError(f"source tree mismatch: {record['name']}")
            results.append({'name': record['name'], 'patches': len(patches),
                            'tree': result['tree']})
        print(json.dumps({'status': 'pinned_sources_verified', 'sources': results}, indent=2))
        return 0
    if args.action == 'tools':
        item = external_source.source('xpwn')
        result = external_source.replay(item, external_source.checked_patches(item))
        if not result['matches_recorded_tree']:
            raise ValueError('xpwn source tree differs from recorded pin')
        build_dir = args.work_dir / 'tools/xpwn-build'
        subprocess.run(['cmake', '-S', str(item['checkout_path']), '-B', str(build_dir),
                        '-DCMAKE_POLICY_VERSION_MINIMUM=3.5'], check=True)
        subprocess.run(['cmake', '--build', str(build_dir), '--target', 'hfsplus', '-j2'],
                       check=True)
        binary = build_dir / 'hfs/hfsplus'
        if not binary.is_file():
            raise ValueError('hfsplus build did not create the expected tool')
        print(json.dumps({'status': 'pinned_hfs_tool_built', 'binary': str(binary)}, indent=2))
        return 0
    profile = PROFILES[args.profile]
    name = profile['url'].rsplit('/', 1)[-1]
    destination = args.ipsw or args.work_dir / args.profile / name
    plan = {
        'profile': args.profile,
        'device': profile['device'],
        'build': profile['build'],
        'source_url': profile['url'],
        'expected_size': profile['size'],
        'expected_sha256': profile['sha256'],
        'destination': str(destination),
        'target': args.target,
        'storage_warning': (
            'A future eMMC installation would replace partition metadata and OS/data '
            'regions and can delete existing phone data. Back up and verify recovery first.'
            if args.target == 'emmc' else
            'Native iOS boot from microSD has no accepted physical reproduction.'
        ),
        'status': 'input_planned',
        'remaining': 'profile build, boot staging and physical validation',
    }
    if args.action == 'plan':
        print(json.dumps(plan, indent=2))
        return 0

    if args.action == 'userland':
        source = args.work_dir / args.profile / 'extracted/root.hfs'
        output = args.work_dir / args.profile / 'extracted/userland'
        hfsplus = args.hfsplus or args.work_dir / 'tools/xpwn-build/hfs/hfsplus'
        result = extract_userland(source, output, profile, hfsplus)
        print(json.dumps({'status': 'userland_extracted_and_hash_verified',
                          'profile': args.profile, 'manifest': str(output / 'manifest.json'),
                          'files': [entry['name'] for entry in result['files']]}, indent=2))
        return 0

    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists():
        verify(destination, profile)
    else:
        temporary = destination.with_name(destination.name + '.partial')
        if temporary.exists():
            raise ValueError(f'partial download exists, inspect or remove it: {temporary}')
        try:
            with urllib.request.urlopen(profile['url'], timeout=60) as response, temporary.open('xb') as output:
                for chunk in iter(lambda: response.read(1024 * 1024), b''):
                    output.write(chunk)
            verify(temporary, profile)
            temporary.replace(destination)
        except BaseException:
            temporary.unlink(missing_ok=True)
            raise
    plan['status'] = 'original_input_verified'
    if args.action == 'extract':
        output = args.work_dir / args.profile / 'extracted'
        result = prepare(destination, output, profile,
                         key_source=args.key_source, aes_source=args.aes_source)
        plan['status'] = 'firmware_extracted_and_hash_verified'
        plan['extraction_manifest'] = str(output / 'manifest.json')
        plan['root_hfs_sha256'] = result['root_hfs']['sha256']
        plan['kernel_sha256'] = result['kernel']['sha256']
    print(json.dumps(plan, indent=2))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError, PreparationError,
            external_source.SourceError) as exc:
        print(f'preparation failed: {exc}', file=sys.stderr)
        sys.exit(1)
