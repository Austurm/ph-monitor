"""Validate the release without opening any serial port."""
import hashlib
import json
import re
import struct
import sys
import urllib.request
import zlib
from pathlib import Path


def holds(blob,page):
    """Find the compressed dashboard. Compressor versions differ, so compare it unpacked."""
    for start in re.finditer(rb'\x1f\x8b\x08',blob):
        try:
            if zlib.decompressobj(31).decompress(blob[start.start():])==page:
                return True
        except zlib.error:
            pass
    return False


root=Path(__file__).resolve().parents[1]
base='https://austurm.github.io/ph-monitor/'
manifest=json.loads((root/'firmware/manifest.json').read_text())
version=manifest['version']
assert manifest['new_install_prompt_erase'] is True
sketch=(root/'firmware/ph_monitor/ph_monitor.ino').read_text(encoding='utf8')
assert '\\"firmware\\":\\"'+version+'\\"' in sketch, 'Sketch and manifest versions differ'
assert 'WIFI_SSID = "YOUR_WIFI_NAME"' in sketch and 'WIFI_PASS = "YOUR_WIFI_PASSWORD"' in sketch, 'Own WiFi in a public file'
build,=manifest['builds']
assert build['chipFamily']=='ESP32'
parts=build['parts']
expected=[('bootloader.bin',4096,32768),('partitions.bin',32768,36864),
          ('boot_app0.bin',57344,65536),('application.bin?v='+version,65536,0x150000)]
assert [(part['path'],part['offset']) for part in parts]==[(p,a) for p,a,_ in expected]
html=(root/'index.html').read_bytes().replace(b'\r\n',b'\n')
for text in ['manifest.json?v='+version,'dashboard '+version,"dashboard:'"+version]:
    assert text.encode() in html, text
for name in ['supportsReference','modern','compatible']: # a missed list makes new firmware look unsupported
    assert "'"+version+"'" in re.search('const '+name+'=.*',html.decode())[0], name
for filename,start,end in expected:
    blob=(root/'firmware'/filename.split('?')[0]).read_bytes()
    assert blob and start+((len(blob)+4095)//4096)*4096<=end
    if filename=='partitions.bin':
        assert hashlib.sha256(blob).hexdigest()=='148b959cbff1c38aa8e1d5c0ba9d612c54997b945e56a63f41223eef650653a1'
        assert struct.unpack_from('<II',blob,4)==(0x9000,0x5000)
        assert struct.unpack_from('<II',blob,132)==(0x290000,0x160000)
    if start in (4096,65536):
        assert blob[0]==233 and blob[12:14]==bytes(2)
        assert hashlib.sha256(blob[:-32]).digest()==blob[-32:]
        pos=24
        checksum=0xef
        for _ in range(blob[1]):
            size=struct.unpack_from('<I',blob,pos+4)[0]
            pos+=8
            for byte in blob[pos:pos+size]:
                checksum^=byte
            pos+=size
        assert blob[(pos//16)*16+15]==checksum
    if start==65536:
        assert holds(blob,html), 'Embedded dashboard differs from index.html'
        assert b'YOUR_WIFI_PASSWORD' in blob, 'Own WiFi in a public file'
    print(filename,len(blob),hashlib.sha256(blob).hexdigest())
if '--live' in sys.argv:
    for path in ['', 'firmware/manifest.json?v='+version]+['firmware/'+p for p,_,_ in expected]:
        published=urllib.request.urlopen(base+path,timeout=20).read()
        local=(root/(path.split('?')[0] or 'index.html')).read_bytes()
        assert published==local, 'Deployment mismatch '+(path or 'index.html')
        print('MATCH',path or 'index.html')
