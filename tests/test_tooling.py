"""Offline tests use only original synthetic data. No Apple material is needed."""
from __future__ import annotations
import contextlib
import io
import json
import os
from pathlib import Path
import plistlib
import stat
import struct
import tempfile
import unittest
import zipfile
from unittest.mock import patch
from applehv.firmware import InputError, inspect_ipsw, inspect_8900, inspect_macho, make_fixture, safe_member, sha256
from applehv.manifest import create_manifest, load_manifest, verify_manifest, inventory_directory
from applehv.qemu import prepare_run, property_path, lock_data
from applehv.trace import compare, records
from applehv.cli import main

class Base(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
    def tearDown(self):self.tmp.cleanup()
    def write(self,name,data):
        p=self.root/name;p.parent.mkdir(parents=True,exist_ok=True)
        p.write_bytes(data if isinstance(data,bytes) else data.encode());return p
    def archive(self,entries):
        p=self.root/'input.zip'
        with zipfile.ZipFile(p,'w') as z:
            for name,body in entries:z.writestr(name,body)
        return p
    def inputs(self):
        args={}
        for role in ('bootrom','iboot','nor'):args[role]=str(self.write(role+'.raw','SYNTHETIC-'+role))
        self.write('nand/data','SYNTHETIC-NAND')
        args['nand']=str(self.root/'nand')
        return args
    def manifest(self):
        data=create_manifest(**self.inputs(),build_id='SYNTHETIC',os_version='0.0')
        path=self.write('manifest.json',json.dumps(data));return data,path
    def fake_qemu(self):
        p=self.write('fake-qemu.sh','#!/bin/sh\necho MUST_NOT_RUN\nexit 99\n');p.chmod(0o700);return p

class ArchiveTests(Base):
    def test_historical_build_manifesto_name(self):
        obj=inspect_ipsw(self.archive([('BuildManifesto.plist',plistlib.dumps({'ProductBuildVersion':'SYNTHETIC','ProductVersion':'0.0'}))]))
        self.assertEqual(obj['metadata']['BuildManifesto.plist']['ProductBuildVersion'],'SYNTHETIC')
        self.assertFalse((self.root/'BuildManifesto.plist').exists())
    def test_original_fixture(self):
        make_fixture(self.root/'fx');obj=inspect_ipsw(self.root/'fx/synthetic.zip')
        self.assertEqual(obj['metadata']['Restore.plist']['ProductBuildVersion'],'SYNTHETIC')
        self.assertEqual(obj['authenticity'],'not-verified');self.assertEqual(len(obj['members']),2)
    def test_fixture_deterministic(self):
        make_fixture(self.root/'a');make_fixture(self.root/'b')
        self.assertEqual(sha256(self.root/'a/synthetic.zip'),sha256(self.root/'b/synthetic.zip'))
    def test_fixture_refuses_overwrite(self):
        make_fixture(self.root/'fx')
        with self.assertRaises(FileExistsError):make_fixture(self.root/'fx')
    def test_invalid_zip(self):
        with self.assertRaises(InputError):inspect_ipsw(self.write('bad.zip',b'not a zip'))
    def test_paths_rejected(self):
        for name in ('../x','/x','a/../x','a\\x','C:x','a//x','./x','a\tx'):
            with self.subTest(name=name), self.assertRaises(InputError):safe_member(name)
    def test_traversal_archive(self):
        with self.assertRaises(InputError):inspect_ipsw(self.archive([('../escape','x')]))
        self.assertFalse((self.root.parent/'escape').exists())
    def test_case_collision(self):
        with self.assertRaises(InputError):inspect_ipsw(self.archive([('Data','a'),('data','b')]))
    def test_zip_symlink(self):
        i=zipfile.ZipInfo('link');i.create_system=3;i.external_attr=(stat.S_IFLNK|0o777)<<16
        with self.assertRaises(InputError):inspect_ipsw(self.archive([(i,'elsewhere')]))
    def test_invalid_plist(self):
        with self.assertRaises(InputError):inspect_ipsw(self.archive([('Restore.plist','<broken')]))
    def test_non_dictionary_plist(self):
        with self.assertRaises(InputError):inspect_ipsw(self.archive([('Restore.plist',plistlib.dumps(['a']))]))
    def test_plist_types(self):
        with self.assertRaises(InputError):inspect_ipsw(self.archive([('Restore.plist',plistlib.dumps({'SupportedProductTypes':[b'not-string']}))]))
    def test_bounded_plist(self):
        with self.assertRaises(InputError):inspect_ipsw(self.archive([('Restore.plist',b'x'*(2*1024**2+1))]))
    def test_no_extraction(self):
        inspect_ipsw(self.archive([('nested/data','hello')]))
        self.assertFalse((self.root/'nested').exists())
    def test_file_symlink(self):
        target=self.write('real.zip','not-zip');link=self.root/'link';link.symlink_to(target)
        with self.assertRaises(InputError):inspect_ipsw(link)

class S5L8900Tests(Base):
    def container(self,fmt=3,payload=b'SYNTHETIC-PAYLOAD',sig_offset=None):
        header=bytearray(0x800)
        header[:8]=b'89001.0'+bytes([fmt])
        data_size=len(payload)
        struct.pack_into('<5I',header,8,0,data_size,
                         data_size if sig_offset is None else sig_offset,
                         data_size+0x80,4)
        return bytes(header)+payload+b'S'*0x80+b'CERT'
    def test_encrypted_header_inventory(self):
        obj=inspect_8900(self.write('image.img2',self.container()))
        self.assertTrue(obj['payload_encrypted'])
        self.assertEqual(obj['payload_size_bytes'],len(b'SYNTHETIC-PAYLOAD'))
        self.assertEqual(obj['signature_offset'],0x800+len(b'SYNTHETIC-PAYLOAD'))
        self.assertFalse(obj['executed'])
    def test_plaintext_format(self):
        self.assertFalse(inspect_8900(self.write('image.dfu',self.container(4)))['payload_encrypted'])
    def test_rejects_malformed_layout(self):
        for name,data in (('short',b'89001.0\x03'),('magic',b'BAD!'+self.container()[4:]),
                          ('format',self.container(5)),('signature',self.container(sig_offset=99)),
                          ('length',self.container()[:-1])):
            with self.subTest(name=name),self.assertRaises(InputError):
                inspect_8900(self.write(name,data))

class MachOTests(Base):
    def header(self,n=0,size=0):return struct.pack('<7I',0xfeedface,12,6,2,n,size,0)
    def test_minimal(self):
        obj=inspect_macho(self.write('a.macho',self.header()))
        self.assertFalse(obj['executed']);self.assertEqual(obj['cpu_type'],12)
    def test_wrong_format(self):
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',b'\0'*28))
    def test_short_header(self):
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',b'\xce\xfa\xed\xfe'))
    def test_command_range(self):
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',self.header(1,8)))
    def test_invalid_command_size(self):
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',self.header(1,8)+struct.pack('<II',0,4)))
    def test_command_padding(self):
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',self.header(0,8)+b'\0'*8))
    def test_encryption_inventory_only(self):
        cmd=struct.pack('<5I',0x21,20,48,4,1)
        obj=inspect_macho(self.write('a.macho',self.header(1,20)+cmd+b'data'))
        self.assertEqual(obj['commands'][0]['cryptid'],1);self.assertFalse(obj['executed'])
    def test_encrypted_range_bad(self):
        cmd=struct.pack('<5I',0x21,20,48,500,1)
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',self.header(1,20)+cmd))
    def test_segment_range_bad(self):
        cmd=struct.pack('<II16s8I',1,56,b'__TEXT',0x1000,32,84,20,7,5,0,0)
        with self.assertRaises(InputError):inspect_macho(self.write('a.macho',self.header(1,56)+cmd))
    def thread_command(self,records,cmd=5):
        return struct.pack('<II',cmd,8+len(records))+records
    def test_arm_thread_registers_and_read_only(self):
        values=list(range(13))+[0x8100,0x2201,0x2040,0x13]
        record=struct.pack('<II17I',1,17,*values)
        for command in (4,5):
            with self.subTest(command=command):
                cmd=self.thread_command(record,command)
                raw=self.header(1,len(cmd))+cmd
                path=self.write('a.macho',raw);obj=inspect_macho(path)
                state=obj['commands'][0]['states'][0]
                self.assertTrue(state['decoded'])
                self.assertEqual(state['registers']['r12'],12)
                self.assertEqual(state['registers']['sp'],0x8100)
                self.assertEqual(state['registers']['lr'],0x2201)
                self.assertEqual(state['registers']['pc'],0x2040)
                self.assertEqual(state['registers']['cpsr'],0x13)
                self.assertFalse(obj['executed']);self.assertEqual(path.read_bytes(),raw)
    def test_multiple_thread_flavors(self):
        records=struct.pack('<III',99,1,0xdeadbeef)+struct.pack('<II17I',1,17,*range(17))
        cmd=self.thread_command(records)
        states=inspect_macho(self.write('a.macho',self.header(1,len(cmd))+cmd))['commands'][0]['states']
        self.assertEqual(states[0],{'flavor':99,'count':1,'decoded':False})
        self.assertEqual(states[1]['registers']['pc'],15)
    def test_thread_flavor_depends_on_cpu(self):
        cmd=self.thread_command(struct.pack('<III',1,1,0xdeadbeef))
        header=struct.pack('<7I',0xfeedface,7,3,2,1,len(cmd),0)
        state=inspect_macho(self.write('x86.macho',header+cmd))['commands'][0]['states'][0]
        self.assertFalse(state['decoded']);self.assertNotIn('registers',state)
    def test_thread_records_must_fit_own_command(self):
        cmd=self.thread_command(struct.pack('<II',1,17))
        following=struct.pack('<II17I',0,76,*range(17))
        with self.assertRaisesRegex(InputError,'exceeds load command'):
            inspect_macho(self.write('a.macho',self.header(2,len(cmd)+len(following))+cmd+following))
    def test_malformed_thread_records(self):
        cases=[b'',struct.pack('<I',1),struct.pack('<II',1,0xffffffff),
               struct.pack('<II16I',1,16,*range(16)),
               struct.pack('<II18I',1,18,*range(18)),
               struct.pack('<III',99,0,123)]
        for record in cases:
            with self.subTest(record_length=len(record)),self.assertRaises(InputError):
                cmd=self.thread_command(record)
                inspect_macho(self.write('a.macho',self.header(1,len(cmd))+cmd))
    def test_thread_state_limit_is_global(self):
        cmd=self.thread_command(struct.pack('<II',99,0)*512)
        obj=inspect_macho(self.write('a.macho',self.header(2,len(cmd)*2)+cmd*2))
        self.assertEqual(sum(len(c['states']) for c in obj['commands']),1024)
        extra=self.thread_command(struct.pack('<II',99,0))
        with self.assertRaisesRegex(InputError,'1,024 thread states'):
            inspect_macho(self.write('a.macho',self.header(3,len(cmd)*2+len(extra))+cmd*2+extra))

class ManifestTests(Base):
    def test_roundtrip(self):
        data,path=self.manifest();report=verify_manifest(load_manifest(path))
        self.assertTrue(report['integrity_verified']);self.assertFalse(report['boot_compatibility_verified'])
    def test_detects_file_change(self):
        data,path=self.manifest();Path(data['assets']['iboot']['path']).write_bytes(b'changed')
        with self.assertRaises(InputError):verify_manifest(load_manifest(path))
    def test_detects_nand_change(self):
        data,path=self.manifest();self.write('nand/data','changed')
        with self.assertRaises(InputError):verify_manifest(load_manifest(path))
    def test_detects_new_nand_file(self):
        data,path=self.manifest();self.write('nand/new','changed')
        with self.assertRaises(InputError):verify_manifest(load_manifest(path))
    def test_tree_symlink(self):
        self.inputs();(self.root/'nand/link').symlink_to(self.root/'nor.raw')
        with self.assertRaises(InputError):inventory_directory(self.root/'nand')
    def test_empty_tree(self):
        (self.root/'empty').mkdir()
        with self.assertRaises(InputError):inventory_directory(self.root/'empty')
    def test_tree_file_limit_remains_enforced(self):
        for name in ('a','b','c'):self.write('nand/'+name,'SYNTHETIC')
        with patch('applehv.manifest.MAX_TREE_FILES',2):
            with self.assertRaisesRegex(InputError,'file-count policy'):
                inventory_directory(self.root/'nand')
        with patch('applehv.manifest.MAX_TREE_FILES',3):
            self.assertEqual(len(inventory_directory(self.root/'nand')['files']),3)
    def test_build_label(self):
        with self.assertRaises(InputError):create_manifest(**self.inputs(),build_id='../bad',os_version='1.1.4')
    def test_rejects_false_success(self):
        data,path=self.manifest();data['boot_validated']=True;path.write_text(json.dumps(data))
        with self.assertRaises(InputError):load_manifest(path)
    def test_rejects_bootrom_claim(self):
        data,path=self.manifest();data['boot_stage']='bootrom';path.write_text(json.dumps(data))
        with self.assertRaises(InputError):load_manifest(path)
    def test_schema_bool_not_integer(self):
        data,path=self.manifest();data['schema_version']=True;path.write_text(json.dumps(data))
        with self.assertRaises(InputError):load_manifest(path)

class LaunchPlanTests(Base):
    def test_explicit_sysic_epoch_and_unchanged_default(self):
        _,path=self.manifest();q=self.fake_qemu()
        for epoch in (None,0,3,255):
            with self.subTest(epoch=epoch):
                report=prepare_run(path,self.root/('run-'+str(epoch)),q,headless=True,sysic_epoch=epoch)
                machine=report['argv'][report['argv'].index('-M')+1]
                self.assertEqual(report['sysic_epoch'],epoch)
                if epoch is None:self.assertNotIn('sysic-epoch=',machine)
                else:self.assertIn(f',sysic-epoch={epoch}',machine)
                self.assertEqual(report['state'],'prepared-not-executed')
    def test_invalid_sysic_epoch_has_no_outputs(self):
        _,path=self.manifest();q=self.fake_qemu();out=self.root/'run'
        for epoch in (-1,256,True,3.0,'3'):
            with self.subTest(epoch=epoch),self.assertRaisesRegex(InputError,'SYSIC epoch'):
                prepare_run(path,out,q,sysic_epoch=epoch)
            self.assertFalse(out.exists())
    def test_work_copies_and_no_execution(self):
        data,path=self.manifest();q=self.fake_qemu();out=self.root/'run'
        report=prepare_run(path,out,q,headless=True)
        self.assertEqual(report['state'],'prepared-not-executed');self.assertFalse(report['firmware_boot_tested'])
        self.assertIn('tcg',report['argv']);self.assertEqual((out/'run.sh').stat().st_mode & 0o111,0)
        (out/'nor.bin').write_bytes(b'guest modification')
        self.assertTrue(verify_manifest(data)['integrity_verified'])
    def test_existing_destination_rejected(self):
        _,path=self.manifest();out=self.root/'run';out.mkdir()
        with self.assertRaises(InputError):prepare_run(path,out,self.fake_qemu())
    def test_nested_nand_destination_rejected(self):
        _,path=self.manifest()
        with self.assertRaises(InputError):prepare_run(path,self.root/'nand/run',self.fake_qemu())
    def test_comma_path(self):
        with self.assertRaises(InputError):property_path(self.root/'comma,path')
    def test_control_path(self):
        with self.assertRaises(InputError):property_path(self.root/'tab\there')
    def test_non_executable_qemu(self):
        _,path=self.manifest();q=self.write('qemu','not executable')
        with self.assertRaises(InputError):prepare_run(path,self.root/'run',q)
    def test_source_must_match_manifest(self):
        _,path=self.manifest();self.write('nor.raw','corrupted')
        with self.assertRaises(InputError):prepare_run(path,self.root/'run',self.fake_qemu())
    def test_pin_is_exact(self):
        self.assertEqual(lock_data()['commit'],'501c85c4f8a3503965e38d5d4f30a02c4bc9171c')

class TraceAndCLITests(Base):
    def test_semantic_equality(self):
        a=self.write('a.jsonl','{"x":1,"y":2}\n');b=self.write('b.jsonl','{"y":2,"x":1}\n')
        self.assertTrue(compare(a,b)['equal'])
    def test_difference(self):
        a=self.write('a.jsonl','{"x":1}\n');b=self.write('b.jsonl','{"x":2}\n')
        self.assertEqual(compare(a,b)['first_difference_line'],1)
    def test_length_difference(self):
        a=self.write('a.jsonl','{}\n');b=self.write('b.jsonl','{}\n{}\n')
        self.assertEqual(compare(a,b)['first_difference_line'],2)
    def test_blank_rejected(self):
        with self.assertRaises(InputError):list(records(self.write('a.jsonl','\n')))
    def test_non_object_rejected(self):
        with self.assertRaises(InputError):list(records(self.write('a.jsonl','[]\n')))
    def test_oversize_line(self):
        with self.assertRaises(InputError):list(records(self.write('a.jsonl','x'*(1024**2+1))))
    def test_cli_doctor(self):
        out=io.StringIO()
        with contextlib.redirect_stdout(out):rc=main(['doctor'])
        self.assertEqual(rc,0);self.assertEqual(json.loads(out.getvalue())['apple_guest_boot'],'not-implemented-in-scaffold')
    def test_cli_no_overwrite(self):
        make_fixture(self.root/'fx');target=self.write('output.json','preserve')
        with contextlib.redirect_stderr(io.StringIO()):rc=main(['inspect-ipsw',str(self.root/'fx/synthetic.zip'),'--output',str(target)])
        self.assertEqual(rc,2);self.assertEqual(target.read_text(),'preserve')
    def test_cli_difference_exit(self):
        a=self.write('a.jsonl','{}\n');b=self.write('b.jsonl','{"x":2}\n')
        with contextlib.redirect_stdout(io.StringIO()):rc=main(['compare-traces',str(a),str(b)])
        self.assertEqual(rc,1)

if __name__=='__main__':unittest.main()
