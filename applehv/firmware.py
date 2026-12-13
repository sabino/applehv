"""Read-only inventory of local inputs. No firmware download or decryption."""
from __future__ import annotations
import hashlib
import json
import plistlib
import re
import stat
import struct
import zipfile
import zlib
from xml.parsers.expat import ExpatError
from pathlib import Path, PurePosixPath

class InputError(ValueError):
    """An input violates an explicit format or resource contract."""

def regular_file(path: str | Path) -> Path:
    p=Path(path).expanduser()
    if p.is_symlink() or not p.is_file():
        raise InputError(f"Expected a regular non-symlink file: {p}")
    return p.resolve()

def sha256(path: str | Path) -> str:
    p=regular_file(path)
    h=hashlib.sha256()
    with p.open('rb') as f:
        for block in iter(lambda: f.read(1024*1024), b''):
            h.update(block)
    return h.hexdigest()

def safe_member(name: str) -> str:
    if not name or '\\' in name or ':' in name or any(ord(c)<32 for c in name):
        raise InputError(f"Unsafe ZIP member name: {name!r}")
    p=PurePosixPath(name)
    if p.is_absolute() or '..' in p.parts or any(x in ('','.','..') for x in name.rstrip('/').split('/')):
        raise InputError(f"Unsafe ZIP member path: {name!r}")
    return p.as_posix().casefold()

def inspect_ipsw(path: str | Path) -> dict:
    """List an IPSW-shaped ZIP, bounded plist metadata, and container hash.

    Inventory does not prove Apple authenticity or inspect encrypted contents.
    ZIP members are never extracted or executed.
    """
    p=regular_file(path)
    result={'schema_version':1,'container_sha256':sha256(p),'size_bytes':p.stat().st_size,
            'kind':'zip-inventory','authenticity':'not-verified','metadata':{},'members':[]}
    try:
        with zipfile.ZipFile(p) as z:
            infos=z.infolist()
            if len(infos)>10000: raise InputError('ZIP exceeds 10,000 members')
            seen=set();total=0
            for info in infos:
                name=safe_member(info.filename)
                if name in seen: raise InputError('Duplicate or case-colliding ZIP member')
                seen.add(name)
                if stat.S_ISLNK((info.external_attr >> 16) & 0xffff):
                    raise InputError('Symbolic links are not allowed')
                if info.flag_bits & 1: raise InputError('ZIP-level encrypted entries are not supported')
                total+=info.file_size
                if info.file_size>2*1024**3 or total>8*1024**3:
                    raise InputError('ZIP declared size exceeds legacy-inventory limits')
                if info.file_size>1024**2 and info.file_size>1000*max(1,info.compress_size):
                    raise InputError('ZIP expansion ratio exceeds policy')
                result['members'].append({'name':info.filename,'size_bytes':info.file_size,
                    'compressed_bytes':info.compress_size,'crc32':f'{info.CRC:08x}'})
            for name in ('Restore.plist','BuildManifest.plist','BuildManifesto.plist'):
                if name not in z.namelist(): continue
                info=z.getinfo(name)
                if info.file_size>2*1024**2: raise InputError('Metadata plist exceeds 2 MiB')
                with z.open(info) as f: raw=f.read(2*1024**2+1)
                if len(raw)>2*1024**2: raise InputError('Metadata plist exceeded bounded read')
                obj=plistlib.loads(raw)
                if not isinstance(obj,dict): raise InputError('Top-level plist must be a dictionary')
                allowed=('ProductType','ProductVersion','ProductBuildVersion','SupportedProductTypes')
                selected={}
                for key in allowed:
                    if key not in obj: continue
                    value=obj[key]
                    if key=='SupportedProductTypes':
                        if not isinstance(value,list) or len(value)>256 or not all(isinstance(x,str) and len(x)<=256 for x in value):
                            raise InputError('SupportedProductTypes must be a bounded string list')
                    elif not isinstance(value,str) or len(value)>256:
                        raise InputError(f'{key} must be a bounded string')
                    selected[key]=value
                result['metadata'][name]=selected
    except (zipfile.BadZipFile, plistlib.InvalidFileException, struct.error, RuntimeError,
            OverflowError, RecursionError, EOFError, zlib.error, ExpatError) as e:
        raise InputError(f'Malformed archive or metadata: {e}') from e
    return result

def inspect_8900(path: str | Path) -> dict:
    """Read an S5L8900 wrapper header; never decrypt or execute its payload."""
    p=regular_file(path)
    size=p.stat().st_size
    with p.open('rb') as f:
        header=f.read(0x800)
    if len(header)!=0x800 or header[:7]!=b'89001.0':
        raise InputError('Expected an S5L8900 1.0 container header')
    fmt=header[7]
    if fmt not in (1,2,3,4):
        raise InputError('Unknown S5L8900 payload format')
    unknown1,data_size,sig_offset,cert_offset,cert_size=struct.unpack_from('<5I',header,8)
    if sig_offset!=data_size or cert_offset!=data_size+0x80 or cert_size>1024*1024:
        raise InputError('Invalid S5L8900 footer layout')
    if size!=0x800+cert_offset+cert_size:
        raise InputError('S5L8900 container length disagrees with header')
    return {'schema_version':1,'kind':'s5l8900-v1-header','sha256':sha256(p),
            'size_bytes':size,'format':fmt,'payload_encrypted':fmt in (1,3),
            'payload_offset':0x800,'payload_size_bytes':data_size,
            'signature_offset':0x800+sig_offset,'signature_size_bytes':0x80,
            'certificate_offset':0x800+cert_offset,'certificate_size_bytes':cert_size,
            'header_unknown1':unknown1,'executed':False,'authenticity':'not-verified'}

def inspect_img3(path: str | Path) -> dict:
    """Inventory bounded IMG3 tags without exposing keybags or decoding DATA.

    A keybag's presence is reported separately from signature authenticity.
    No key, encrypted key material, certificate or executable payload is emitted.
    """
    p=regular_file(path);size=p.stat().st_size
    if not 20 <= size <= 2*1024**3:
        raise InputError('IMG3 size is outside 20 bytes..2 GiB')
    tags=[];keybags=[];data=None;signature_tag=None
    with p.open('rb') as stream:
        header=stream.read(20)
        magic,total,body,signature,image_type=struct.unpack('<4sIII4s',header)
        if magic!=b'3gmI' or total!=size or body!=size-20:
            raise InputError('Invalid IMG3 header or container length')
        offset=20
        while offset<size:
            if len(tags)>=4096 or size-offset<12:
                raise InputError('Truncated or excessive IMG3 tags')
            stream.seek(offset);tag,length,payload=struct.unpack('<4sII',stream.read(12))
            if length<12 or length%4 or length>size-offset or payload>length-12:
                raise InputError('IMG3 tag exceeds its container')
            name=tag[::-1].decode('ascii',errors='replace')
            record={'tag':name,'offset':offset,'size_bytes':length,
                    'payload_offset':offset+12,'payload_size_bytes':payload}
            tags.append(record)
            if tag==b'ATAD':
                if data is not None:raise InputError('Duplicate IMG3 DATA tag')
                data=record
            elif tag==b'GABK':
                if payload<8:raise InputError('Truncated IMG3 keybag header')
                modifier,bits=struct.unpack('<II',stream.read(8))
                if bits not in (128,192,256) or payload<24+bits//8:
                    raise InputError('Invalid IMG3 keybag geometry')
                keybags.append({'modifier':modifier,'key_bits':bits})
            elif tag==b'HSHS':
                if signature_tag is not None:raise InputError('Duplicate IMG3 signature tag')
                signature_tag=offset
            offset+=length
    if data is None:raise InputError('IMG3 has no DATA tag')
    if signature and (signature>size-20 or signature_tag!=signature+20):
        raise InputError('IMG3 signature offset does not identify SHSH')
    return {'schema_version':1,'kind':'img3-tag-inventory','sha256':sha256(p),
            'size_bytes':size,'image_type':image_type[::-1].decode('ascii',errors='replace'),
            'tags':tags,'data':data,'keybag_present':bool(keybags),'keybags':keybags,
            'signature_offset':signature+20 if signature else None,
            'executed':False,'decrypted':False,'authenticity':'not-verified'}

def inspect_macho(path: str | Path) -> dict:
    p=regular_file(path);size=p.stat().st_size
    with p.open('rb') as f:
        header=f.read(28)
        if len(header)!=28 or header[:4]!=b'\xce\xfa\xed\xfe':
            raise InputError('Expected a raw little-endian 32-bit Mach-O. This tool does not decrypt containers.')
        _,cpu,subtype,filetype,ncmds,cmdsize,flags=struct.unpack('<7I',header)
        if ncmds>65536 or cmdsize>16*1024**2 or cmdsize>size-28 or ncmds*8>cmdsize:
            raise InputError('Invalid or excessive Mach-O load-command range')
        data=f.read(cmdsize)
    commands=[];offset=0;thread_state_count=0
    for _ in range(ncmds):
        if offset+8>len(data):raise InputError('Truncated load command')
        cmd,sz=struct.unpack_from('<II',data,offset)
        if sz<8 or sz%4 or sz>len(data)-offset: raise InputError('Invalid load-command size')
        item={'command':cmd,'size_bytes':sz}
        if cmd==1:
            if sz<56: raise InputError('Truncated LC_SEGMENT')
            name,va,vs,fo,fs,maxp,initp,nsects,segflags=struct.unpack_from('<16s8I',data,offset+8)
            if nsects>65536 or 56+nsects*68>sz:raise InputError('Invalid segment section count')
            if fo>size or fs>size-fo:raise InputError('Segment exceeds file')
            item.update(name=name.split(b'\0')[0].decode('ascii',errors='replace'),
                        vmaddr=va,vmsize=vs,fileoff=fo,filesize=fs,nsects=nsects)
        elif cmd==0x21:
            if sz<20:raise InputError('Truncated LC_ENCRYPTION_INFO')
            cryptoff,cryptsize,cryptid=struct.unpack_from('<III',data,offset+8)
            if cryptoff>size or cryptsize>size-cryptoff:raise InputError('Crypt range exceeds file')
            item.update(cryptoff=cryptoff,cryptsize=cryptsize,cryptid=cryptid)
        elif cmd in (4,5):  # LC_THREAD / LC_UNIXTHREAD
            # Format references: docs/22-kernel-entry-contract.md. These are
            # file-declared registers, not proof of a bootloader's CPU state.
            cursor=offset+8;end=offset+sz;states=[]
            if cursor==end:raise InputError('Empty Mach-O thread command')
            while cursor<end:
                if end-cursor<8:raise InputError('Truncated thread-state header')
                flavor,count=struct.unpack_from('<II',data,cursor);cursor+=8
                if count>(end-cursor)//4:raise InputError('Thread state exceeds load command')
                thread_state_count+=1
                if thread_state_count>1024:raise InputError('Mach-O exceeds 1,024 thread states')
                state={'flavor':flavor,'count':count,'decoded':False}
                if cpu==12 and flavor==1:
                    if count!=17:raise InputError('Expected 17 words for 32-bit ARM_THREAD_STATE')
                    values=struct.unpack_from('<17I',data,cursor)
                    names=[f'r{i}' for i in range(13)]+['sp','lr','pc','cpsr']
                    state.update(decoded=True,kind='arm-thread-state',registers=dict(zip(names,values)))
                states.append(state);cursor+=count*4
            item['states']=states
        commands.append(item);offset+=sz
    if offset!=len(data):raise InputError('Load commands do not cover sizeofcmds')
    return {'schema_version':1,'sha256':sha256(p),'size_bytes':size,'kind':'macho32-le',
            'cpu_type':cpu,'cpu_subtype':subtype,'filetype':filetype,'flags':flags,
            'commands':commands,'executed':False,'authenticity':'not-verified'}

def make_fixture(out: str | Path) -> dict:
    """Generate original, clearly synthetic parser fixtures, not bootable firmware."""
    p=Path(out)
    p.mkdir(parents=True,exist_ok=False)
    macho=struct.pack('<7I',0xfeedface,12,6,2,0,0,0)+b'SYNTHETIC-NOT-APPLE\0'
    (p/'synthetic.macho').write_bytes(macho)
    metadata={'ProductType':'SyntheticLab1,1','ProductVersion':'0.0-test',
              'ProductBuildVersion':'SYNTHETIC'}
    with zipfile.ZipFile(p/'synthetic.zip','w',compression=zipfile.ZIP_STORED) as z:
        for name,data in [('Restore.plist',plistlib.dumps(metadata)),('synthetic.macho',macho)]:
            i=zipfile.ZipInfo(name,date_time=(2000,1,1,0,0,0));i.external_attr=0o100644<<16
            z.writestr(i,data)
    return {'directory':str(p),'synthetic':True,'bootable':False}
