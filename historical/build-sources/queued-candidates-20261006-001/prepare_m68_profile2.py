from pathlib import Path
import hashlib,json,sys
R=Path.cwd();H=R/'work/queued-candidates-20261006-001';P=H/'m68-trial-cow2';sys.path.insert(0,str(R))
from applehv.uboot_guard import crc32_guard,guarded_boot
from scripts.build_pinephone_uboot_bundle import legacy_script
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
loaders=[('initializer.bin',0x40080000),('kernel.bin',0x50000000),('device-tree.bin',0x50670000),('bootargs.bin',0x50678000),('storage.bin',0x50680000),('display.bin',0x506a0000),('audio.bin',0x506b0000),('console.bin',0x506c0000),('timer.bin',0x506d0000),('board.dtb',0x4fa00000),('applelogo-grey.bin',0x43008000),('applelogo-xrgb8888.bin',0x57f00000)]
steps=['setenv stdout serial','setenv stderr serial','gpio set 106 && gpio clear 102 && gpio clear 105 && gpio clear 107']
for name,address in loaders:
 b=(P/name).read_bytes();steps += [f'fatload mmc 1:3 {address:#x} /profiles/m68-manual-cow-trial2/{name}',f'test "${{filesize}}" = "{len(b):x}"',crc32_guard(address,b)]
steps+=['setenv bootargs','echo AHV_M68_MANUAL_COW_TRIAL camera-replay=off physical-writes=0','mw.l 0x01f00100 0x5ab946a5']
c=guarded_boot(steps);(P/'native.guarded.cmd').write_text(c);(P/'native.guarded.scr').write_bytes(legacy_script(c))
m=json.loads((R/'work/owner-feedback-20261005-001/m68-manual-halt-profile2/manifest.json').read_text());m.update(profile='m68-manual-cow-trial2',explicit_trial=True,physical_writes_enabled=False,writes_volatile_only=True,volatile_data_bytes=33554432,boot_watchdog_seconds=16,runtime_cutoff_seconds=None,production_changed=False,physical_executed=False,staged=False,loaders=[dict(name=n,address=hex(a),bytes=(P/n).stat().st_size,sha256=sha(P/n)) for n,a in loaders],watchdog_report_sha256=sha(H/'m68-watchdog2/report.json'))
m['files']=[dict(name=p.name,bytes=p.stat().st_size,sha256=sha(p)) for p in sorted(P.iterdir()) if p.name!='manifest.json'];(P/'manifest.json').write_text(json.dumps(m,indent=2)+'\n')
print('Manual M68 COW profile guards complete')
