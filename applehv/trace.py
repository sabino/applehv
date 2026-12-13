"""Strict, streaming JSONL differential reports for deterministic experiments."""
from __future__ import annotations
import json
from itertools import zip_longest
from pathlib import Path
from .firmware import InputError, regular_file
MAX_LINE=1024*1024

def records(path: str | Path):
    with regular_file(path).open(encoding='utf-8') as f:
        n=0
        while True:
            line=f.readline(MAX_LINE+1)
            if not line:break
            n+=1
            if len(line)>MAX_LINE:raise InputError(f'Trace line {n} exceeds 1 MiB')
            if not line.strip():raise InputError(f'Blank trace line {n}')
            try:obj=json.loads(line)
            except ValueError as e:raise InputError(f'Invalid JSON on line {n}') from e
            if not isinstance(obj,dict):raise InputError('Trace records must be objects')
            yield obj

def compare(left: str | Path,right: str | Path) -> dict:
    missing=object();count=0
    for count,(a,b) in enumerate(zip_longest(records(left),records(right),fillvalue=missing),1):
        if a!=b:
            return {'schema_version':1,'equal':False,'first_difference_line':count,
                    'left':None if a is missing else a,'right':None if b is missing else b,
                    'interpretation':'Difference found; trace equality alone never proves CPU equivalence'}
    return {'schema_version':1,'equal':True,'records_compared':count,
            'interpretation':'Selected records match; unrecorded machine state is not checked'}
