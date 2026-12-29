#!/usr/bin/env python3
"""Create the reader folders and deploy supplied fonts without replacing files."""
import argparse
from pathlib import Path
from zipfile import ZipFile
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('directory',type=Path,help='existing mounted SD card or simulator directory')
p.add_argument('--fonts',type=Path,default=Path(__file__).resolve().parents[1]/'bookerly.zip')
a=p.parse_args()
if not a.directory.is_dir():p.error('destination must be an existing directory')
for name in ('books','fonts','reader/cache','reader/state'):(a.directory/name).mkdir(parents=True,exist_ok=True)
with ZipFile(a.fonts) as z:
    for name in ('Bookerly.ttf','Bookerly Bold.ttf','Bookerly Italic.ttf','Bookerly Bold Italic.ttf'):
        dest=a.directory/'fonts'/name
        if dest.exists():print('Keeping',dest);continue
        info=z.getinfo(name)
        if info.file_size>2*1024*1024:raise ValueError('Font exceeds firmware limit: '+name)
        with dest.open('xb') as output:output.write(z.read(name))
        print('Wrote',dest)
print('Copy EPUB novels into',a.directory/'books')
