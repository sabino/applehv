#!/usr/bin/env python3
"""Compare two private, inert HFS extraction catalogs; write a new JSON report."""
import argparse,json
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from applehv.filesystem_catalog import compare_catalogs
from applehv.firmware import InputError

def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('old',type=Path)
    p.add_argument('new',type=Path);p.add_argument('--output',type=Path,required=True);a=p.parse_args(argv)
    try:
        result=compare_catalogs(a.old,a.new)
        with a.output.open('x') as f:f.write(json.dumps(result,indent=2)+'\n')
    except (InputError,OSError) as e:p.exit(2,str(e)+'\n')
    print(json.dumps(result['counts'],indent=2));return 0

if __name__=='__main__':sys.exit(main())
