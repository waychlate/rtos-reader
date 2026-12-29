#!/usr/bin/env python3
"""Generate self-authored EPUB/image fixtures; use supplied fonts locally."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED
import sys
root=Path(sys.argv[1] if len(sys.argv)>1 else 'build/fixtures')
for folder in ('books','fonts','reader/cache','reader/state'):(root/folder).mkdir(parents=True,exist_ok=True)
with ZipFile('bookerly.zip') as z:
    for name in ('Bookerly.ttf','Bookerly Bold.ttf','Bookerly Italic.ttf','Bookerly Bold Italic.ttf'):
        (root/'fonts'/name).write_bytes(z.read(name))
png=Path('tests/assets/illustration.png').read_bytes();jpg=Path('tests/assets/illustration.jpg').read_bytes()
container='<container><rootfiles><rootfile full-path="OPS/package.opf"/></rootfiles></container>'
paragraph='The little reader turns a page. English punctuation: “Hello”—it’s working! <em>Quiet words</em> and <strong>clear thoughts</strong> fill the screen. '
chapter='<html><head><title>Hidden title</title><style>hidden styles</style></head><body><h1>First Chapter</h1><p>'+paragraph*12+'</p><img src="../images/picture.png"/><p>'+paragraph*40+'</p><img src="../images/photo.jpg"/><p>The chapter ends here.</p></body></html>'
for version in (2,3):
    nav='<nav><ol><li><a href="text/first.xhtml">The Beginning</a></li><li><a href="text/second.xhtml">The Ending</a></li></ol></nav>' if version==3 else '<ncx><navMap><navPoint><navLabel><text>The Beginning</text></navLabel><content src="text/first.xhtml"/></navPoint><navPoint><navLabel><text>The Ending</text></navLabel><content src="text/second.xhtml"/></navPoint></navMap></ncx>'
    navitem='<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>' if version==3 else '<item id="nav" href="nav.ncx" media-type="application/x-dtbncx+xml"/>'
    package=f'<package version="{version}.0"><metadata><dc:title xmlns:dc="x">Little Paper Reader {version}</dc:title></metadata><manifest>{navitem}<item id="second" href="text/second.xhtml" media-type="application/xhtml+xml"/><item id="first" href="text/first.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="first"/><itemref idref="second"/></spine></package>'
    with ZipFile(root/'books'/f'novel{version}.epub','w',ZIP_DEFLATED) as z:
        z.writestr('mimetype','application/epub+zip',compress_type=ZIP_STORED)
        z.writestr('META-INF/container.xml',container);z.writestr('OPS/package.opf',package)
        z.writestr('OPS/'+('nav.xhtml' if version==3 else 'nav.ncx'),nav)
        z.writestr('OPS/text/second.xhtml','<html><body><h1>Second Chapter</h1><p>The end. A peaceful finish.</p></body></html>')
        z.writestr('OPS/text/first.xhtml',chapter)
        z.writestr('OPS/images/picture.png',png);z.writestr('OPS/images/photo.jpg',jpg)
(root/'image.png').write_bytes(png);(root/'image.jpg').write_bytes(jpg)
print(root)

# Adversarial files live outside /books so library tests remain deterministic.
import struct, zlib
bad=root/'adversarial';bad.mkdir(exist_ok=True)
(bad/'invalid.epub').write_bytes(b'not a zip')
with ZipFile(root/'books/novel3.epub') as src:
    entries={n:src.read(n) for n in src.namelist()}
    for kind in ('stored','fixed','missing','placeholder','oversized'):
        content=dict(entries)
        if kind=='fixed':content['OPS/package.opf']=content['OPS/package.opf'].replace(b'<metadata>',b'<metadata><meta property="rendition:layout">pre-paginated</meta>')
        if kind=='missing':del content['OPS/text/first.xhtml']
        if kind=='placeholder':content['OPS/images/picture.png']=b'unsupported image'
        with ZipFile(bad/(kind+'.epub'),'w',ZIP_STORED if kind=='stored' else ZIP_DEFLATED) as out:
            for n,data in content.items():out.writestr(n,data)
    data=bytearray((bad/'oversized.epub').read_bytes());at=0
    while True:
        at=data.find(b'PK\x01\x02',at)
        if at<0:break
        length=struct.unpack_from('<H',data,at+28)[0]
        if data[at+46:at+46+length]==b'OPS/text/first.xhtml':struct.pack_into('<I',data,at+24,2*1024*1024+1);break
        at+=4
    (bad/'oversized.epub').write_bytes(data)
    with ZipFile(root/'books/novel3.epub') as source:
        info=source.getinfo('OPS/text/first.xhtml');offset=info.header_offset+30+len(info.filename.encode())+len(info.extra)
    data=bytearray((root/'books/novel3.epub').read_bytes());data[offset+1]^=0x80;(bad/'corrupt.epub').write_bytes(data)
    with ZipFile(bad/'too-many.epub','w') as out:
        for i in range(1025):out.writestr(str(i),'')
data=bytearray(png);struct.pack_into('>I',data,16,2049);(bad/'huge.png').write_bytes(data)
data=bytearray(png);data[-1]^=1;(bad/'bad-crc.png').write_bytes(data)
