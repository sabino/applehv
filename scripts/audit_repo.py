#!/usr/bin/env python3
"""Source-tree hygiene and documentation checks, not a complete secret/legal audit."""
from pathlib import Path
import json
import os
import re
import sys
ROOT=Path(__file__).resolve().parents[1]
SKIP={'.git','work','firmware','vendor','dist','__pycache__','.pytest_cache','.venv'}
BANNED={'.ipsw','.dmg','.rom','.img','.qcow2','.bin','.elf','.o','.a'}
def candidates(root=ROOT):
    # Prune before descending: work/vendor can contain millions of NAND pages.
    for directory, subdirs, filenames in os.walk(root):
        parent=Path(directory)
        def included(name):
            return (name not in SKIP and not name.endswith('.egg-info')
                    and not (parent == root and name.startswith('build')))
        subdirs[:]=[name for name in subdirs if included(name)]
        for name in filenames:
            p=parent/name
            if included(name) and p.is_file():yield p

def main():
    errors=[];files=list(candidates());json_count=0;md_count=0
    registry=json.loads((ROOT/'sources/sources.json').read_text())
    source_ids={s['id'] for s in registry['sources']}
    for p in files:
        if p.suffix.lower() in BANNED:errors.append(f'Forbidden distributable extension: {p.relative_to(ROOT)}')
        if p.suffix=='.json':
            try:json.loads(p.read_text());json_count+=1
            except (ValueError,UnicodeError) as e:errors.append(f'Invalid JSON: {p}: {e}')
        if p.suffix=='.md':
            md_count+=1;text=p.read_text()
            for target in re.findall(r'\]\(([^)]+)\)',text):
                if '://' in target or target.startswith('#'):continue
                target=target.split('#',1)[0]
                if target and not (p.parent/target).exists():errors.append(f'Broken link: {p.relative_to(ROOT)} -> {target}')
            for group in re.findall(r'\[(S\d{2}(?:, S\d{2})*)\]',text):
                for sid in group.split(', '):
                    if sid not in source_ids:errors.append(f'Unknown source: {sid}')
    machines=json.loads((ROOT/'applehv/data/machines.json').read_text())
    # No scaffold profile may acquire a passed Apple build without a reviewed release.
    profiles=machines.get('machines',machines.get('profiles',[]))
    for profile in profiles:
        if profile.get('validated_builds'):errors.append('Unexpected validated build in scaffold profile')
    result={'audit':'pass' if not errors else 'fail','source_files':len(files),'json_files':json_count,
            'markdown_files':md_count,'errors':errors,'limitations':'Not a comprehensive secret scan, copyright audit or hardware validation.'}
    print(json.dumps(result,indent=2));return bool(errors)
if __name__=='__main__':sys.exit(main())
