"""Build the four files used by ESP Web Tools. Does not access any serial port."""
from pathlib import Path
import hashlib
import json
import subprocess
import sys
import tempfile

firmware = Path(__file__).resolve().parent
root = firmware.parent
sketch = firmware / 'ph_monitor'
html = (root / 'index.html').read_text(encoding='utf-8')
if ')PHPAGE"' in html:
    raise ValueError('Dashboard contains the raw string delimiter')
header = '#pragma once\nconst char INDEX_HTML[] PROGMEM = R"PHPAGE(' + html + ')PHPAGE";\n'
(sketch / 'page.h').write_text(header, encoding='utf-8', newline='\n')

def package(build):
    subprocess.run(['arduino-cli', 'compile', '--fqbn', 'esp32:esp32:esp32',
                    '--jobs', '5', '--build-path', str(build), str(sketch)], check=True)
    manifest = json.loads((firmware / 'manifest.json').read_text())
    if manifest.get('new_install_prompt_erase') is not True:
        raise ValueError('Full erase must never be automatic')
    if manifest['version'] != '1.6.1' or manifest['builds'][0]['chipFamily'] != 'ESP32':
        raise ValueError('Unexpected release version or chip')
    parts = manifest['builds'][0]['parts']
    layout = [('bootloader.bin', 0x1000, 0x8000, 'ph_monitor.ino.bootloader.bin'),
              ('partitions.bin', 0x8000, 0x9000, 'ph_monitor.ino.partitions.bin'),
              ('boot_app0.bin', 0xe000, 0x10000, 'boot_app0.bin'),
              ('application.bin', 0x10000, 0x150000, 'ph_monitor.ino.bin')]
    if parts != [dict(path=name + ('?v=' + manifest['version'] if name == 'application.bin' else ''), offset=start) for name,start,_,_ in layout]:
        raise ValueError('Unexpected flash offsets')
    files = {}
    for name,start,limit,src in layout:
        blob = (build / src).read_bytes()
        if not blob or start + ((len(blob)+4095)//4096)*4096 > limit:
            raise ValueError('Invalid flash range for ' + name)
        if name == 'partitions.bin' and hashlib.sha256(blob).hexdigest() != '148b959cbff1c38aa8e1d5c0ba9d612c54997b945e56a63f41223eef650653a1':
            raise ValueError('Partition table changed. Refusing to release an incompatible update.')
        if name in ('bootloader.bin','application.bin'):
            if blob[0] != 0xe9 or blob[12:14] != bytes(2) or hashlib.sha256(blob[:-32]).digest() != blob[-32:]:
                raise ValueError('Invalid ESP32 image ' + name)
        if name == 'application.bin' and html.encode() not in blob:
            raise ValueError('Embedded dashboard mismatch')
        files[name] = blob
    for name,blob in files.items():
        (firmware / name).write_bytes(blob)

if __name__ == '__main__':
    if len(sys.argv) == 2:
        package(Path(sys.argv[1]).resolve())
    else:
        with tempfile.TemporaryDirectory() as folder:
            package(Path(folder))
