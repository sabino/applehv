import json
from pathlib import Path
import tempfile
import unittest
from applehv.filesystem_catalog import compare_catalogs,read_catalog
from applehv.firmware import InputError

def file(name,digest='a'*64,mode='-rw-r--r--'):
    return {'path':name,'sha256':digest,'Size':'10','Folder':'-','Mode':mode}

class CatalogTests(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.old=Path(self.tmp.name)/'old.json';self.new=Path(self.tmp.name)/'new.json'
    def tearDown(self):self.tmp.cleanup()
    def write(self,path,entries):path.write_text(json.dumps({'schema_version':1,'entries':entries}))
    def test_complete_comparison_without_following_guest_links(self):
        self.write(self.old,[file('same'),file('changed'),file('removed'),file('etc','c'*64,'lrwxr-xr-x')])
        self.write(self.new,[file('same'),file('changed','b'*64),file('added'),file('etc','c'*64)])
        before=[p.read_bytes() for p in (self.old,self.new)];r=compare_catalogs(self.old,self.new)
        self.assertEqual(r['counts'],{'old_files':4,'new_files':4,'unchanged_file_content':2,'changed_file_content':1,'added_files':1,'removed_files':1,'changed_types':1,'changed_mode_size_or_link':1})
        self.assertEqual(r['paths']['content_changed'],['changed']);self.assertFalse(r['guest_paths_opened'])
        self.assertEqual(before,[p.read_bytes() for p in (self.old,self.new)])
    def test_invalid_and_duplicate_paths(self):
        for entries in ([file('../outside')],[file('/etc/passwd')],[file('a'),file('a')],[file('a','bad')],[{'path':'a','Mode':'-rw-r--r--','Folder':'-','Size':'3'}]):
            self.write(self.old,entries)
            with self.assertRaises(InputError):read_catalog(self.old)
    def test_hfs_control_character_name_preserved_as_metadata(self):
        self.write(self.old,[file('.HFS+ Private Directory Data\r/inode')])
        self.assertIn('.HFS+ Private Directory Data\r/inode',read_catalog(self.old))
    def test_bad_json_and_symlink_input(self):
        self.old.write_text('[]')
        with self.assertRaises(InputError):read_catalog(self.old)
        self.new.symlink_to(self.old)
        with self.assertRaises(InputError):read_catalog(self.new)

if __name__=='__main__':unittest.main()
