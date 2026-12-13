"""Compare bounded preservation catalogs without opening guest file paths."""
import json
from pathlib import Path, PurePosixPath
import re
from .firmware import InputError, regular_file, sha256

def read_catalog(path):
    path=regular_file(path)
    if path.stat().st_size>32*1024**2:raise InputError('Catalog exceeds 32 MiB')
    try:catalog=json.loads(path.read_text())
    except (ValueError,UnicodeError,RecursionError) as e:raise InputError('Invalid catalog JSON') from e
    if not isinstance(catalog,dict) or catalog.get('schema_version')!=1:
        raise InputError('Expected preservation catalog schema 1')
    entries=catalog.get('entries')
    if not isinstance(entries,list) or len(entries)>100000:raise InputError('Invalid catalog entry count')
    result={}
    for entry in entries:
        if not isinstance(entry,dict):raise InputError('Catalog entry must be an object')
        name=entry.get('path');kind=entry.get('Folder');mode=entry.get('Mode')
        if (not isinstance(name,str) or len(name)>4096 or '\0' in name or
            PurePosixPath(name).is_absolute() or
            (name!='' and any(p in ('.','..','') for p in name.split('/')))):
            raise InputError('Unsafe or invalid catalog path')
        if name in result:raise InputError('Duplicate catalog path')
        if kind not in ('+','-') or not isinstance(mode,str) or len(mode)!=10:
            raise InputError('Invalid catalog file kind or mode')
        if (kind=='+' and mode[0]!='d') or (kind=='-' and mode[0] not in ('-','l')) or (not name and kind!='+'):
            raise InputError('Catalog mode and path disagree with file kind')
        if kind=='-':
            digest=entry.get('sha256');size=entry.get('Size')
            if not isinstance(digest,str) or not re.fullmatch('[0-9a-f]{64}',digest):
                raise InputError('Missing or invalid catalog file hash')
            if not isinstance(size,str) or not re.fullmatch('[0-9]{1,12}',size):
                raise InputError('Invalid catalog file size')
        result[name]=entry
    return result

def compare_catalogs(old_path,new_path):
    old=read_catalog(old_path);new=read_catalog(new_path)
    common=old.keys()&new.keys()
    changed=[];same=[];metadata=[];type_changed=[]
    for name in sorted(common):
        a,b=old[name],new[name]
        if (a['Folder'],a['Mode'][0])!=(b['Folder'],b['Mode'][0]):type_changed.append(name)
        if a['Folder']=='-' and b['Folder']=='-':
            (same if a['sha256']==b['sha256'] else changed).append(name)
        if any(a.get(k)!=b.get(k) for k in ('Mode','Size','inert_symlink_target')):metadata.append(name)
    added=sorted(new.keys()-old.keys());removed=sorted(old.keys()-new.keys())
    added_files=[p for p in added if new[p]['Folder']=='-'];removed_files=[p for p in removed if old[p]['Folder']=='-']
    return {'schema_version':1,'kind':'filesystem-catalog-comparison',
            'catalog_sha256':{'old':sha256(old_path),'new':sha256(new_path)},
            'counts':{'old_files':sum(e['Folder']=='-' for e in old.values()),
                      'new_files':sum(e['Folder']=='-' for e in new.values()),
                      'unchanged_file_content':len(same),'changed_file_content':len(changed),
                      'added_files':len(added_files),'removed_files':len(removed_files),
                      'changed_types':len(type_changed),'changed_mode_size_or_link':len(metadata)},
            'paths':{'added':added,'removed':removed,'content_changed':changed,
                     'content_unchanged':same,'type_changed':type_changed,'metadata_changed':metadata},
            'guest_paths_opened':False,
            'limitations':'Logical data hashes and listed modes/size/link targets; timestamps, ownership, xattrs and hardlink identity remain in original HFS images.'}
