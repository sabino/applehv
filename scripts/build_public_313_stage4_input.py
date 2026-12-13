"""Merge the 7E18 Stage 4 input slot from checked private local inputs."""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from applehv.device_tree import AppleTreeNode,parse_apple_tree,add_apple_child_bytes
p=argparse.ArgumentParser(description=__doc__)
for name in ('input','base','original','stock-tree','calibration-tree','out'):
 p.add_argument('--'+name,type=Path,required=True)
a=p.parse_args()
I,base,original,stock_tree,calibration_tree,O=(getattr(a,name).resolve() for name in
 ('input','base','original','stock_tree','calibration_tree','out'))
work_root=(ROOT/'work').resolve()
if not all(path.is_relative_to(work_root) for path in (I,base,original,stock_tree,calibration_tree,O)):
 p.error('all inputs and output must be beneath ignored work/')
if O.exists(): p.error('output directory already exists')
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
b=json.loads((base/'build-report.json').read_text());before={n:sha(base/n) for n in b['files']};assert before==b['files']
r=json.loads((I/'report.json').read_text());assert sha(I/'kernel.bin')==r['kernel_output_sha256'] and sha(I/'timer.bin')==r['timer_output_sha256']
assert sha(original/'kernel.bin')==r['kernel_input_sha256'];assert sha(original/'module.bin')==r['timer_input_sha256']
O.mkdir()
for n in before:shutil.copyfile(base/n,O/n)
x=bytearray((base/'kernel.bin').read_bytes());old=(original/'kernel.bin').read_bytes();new=(I/'kernel.bin').read_bytes();changes=[]
assert len(x)==len(old)==len(new)
for index,(a,c) in enumerate(zip(old,new)):
 if a!=c:
  assert x[index]==a
  x[index]=c;changes.append(index)
(O/'kernel.bin').write_bytes(x)
m=bytearray((base/'module.bin').read_bytes());n=(I/'timer.bin').read_bytes();assert not any(m[0x9000:]);assert n[:0x9000]==(original/'module.bin').read_bytes()[:0x9000];m[0x9000:]=n[0x9000:];assert m[:0x9000]==(base/'module.bin').read_bytes()[:0x9000];(O/'module.bin').write_bytes(m)
stock=parse_apple_tree(stock_tree.read_bytes());legacy=parse_apple_tree(calibration_tree.read_bytes())
def node(tree,name):return next(n for n in tree.walk() if n.property('name')==name.encode()+b'\0')
def select(n,keys):return tuple((k,v) for k,v in n.properties if k in keys)
buttons=AppleTreeNode(select(node(stock,'buttons'),{'name','device_type','compatible','AAPL,phandle','button-names'}),())
spi=node(stock,'spi2');touch=node(spi,'multi-touch');old_touch=node(legacy,'multi-touch')
props=list(select(touch,{'name','device_type','reg','AAPL,phandle'}));personality=json.loads((ROOT/'specs/guest/native-bindings.json').read_text())['profiles']['7E18']['input']['touch']['personality'];props.append(('compatible',personality['compatible'].encode()+b'\0'))
# Use the owner's previously accepted private Z2 calibration property; never
# substitute the original 7E18 phone's Z1 calibration or copy it into source.
props.append(('multi-touch-calibration',old_touch.property('multi-touch-calibration')))
touch=AppleTreeNode(tuple(props),());spi=AppleTreeNode(select(spi,{'name','device_type','compatible','AAPL,phandle','#address-cells','#size-cells'}),(touch,))
tree=(base/'device-tree.bin').read_bytes();tree=add_apple_child_bytes(tree,('device-tree',),buttons);tree=add_apple_child_bytes(tree,('device-tree','arm-io'),spi);(O/'device-tree.bin').write_bytes(tree)
args=bytearray((base/'bootargs.bin').read_bytes());struct.pack_into('<I',args,0x34,len(tree));(O/'bootargs.bin').write_bytes(args)
assert before=={n:sha(base/n) for n in before}
b.update(parent=str(base),input_parent=str(I),input_report_sha256=sha(I/'report.json'),input_slot='0xc0809000..0xc0810000',input_slot_bytes=0x7000,input_bytes=r['module_bytes'],input_kernel_changed_bytes=len(changes),input_hardware_functions_published=False,private_z2_calibration_source_sha256=sha(calibration_tree),stock_tree_sha256=sha(stock_tree),files={n:sha(O/n) for n in before},physical_executed=False)
(O/'build-report.json').write_text(json.dumps(b,indent=2)+'\n');print(json.dumps({k:b[k] for k in ('input_bytes','input_kernel_changed_bytes','input_slot','physical_executed')},indent=2))
