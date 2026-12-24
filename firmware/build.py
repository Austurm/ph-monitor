"""Build the four files used by ESP Web Tools. Does not access any serial port."""
from pathlib import Path
import gzip
import hashlib
import json
import subprocess
import sys
import tempfile

firmware = Path(__file__).resolve().parent
root = firmware.parent
sketch = firmware / 'ph_monitor'
page = gzip.compress((root / 'index.html').read_text(encoding='utf-8').encode(), mtime=0)
header = '#pragma once\nconst uint8_t INDEX_GZ[] PROGMEM = {' + ','.join(map(str, page)) + '};\n'
(sketch / 'page.h').write_text(header, encoding='utf-8', newline='\n')

def package(build):
    source = (sketch / 'ph_monitor.ino').read_text(encoding='utf-8')
    if 'WIFI_SSID = "YOUR_WIFI_NAME"' not in source or 'WIFI_PASS = "YOUR_WIFI_PASSWORD"' not in source:
        raise ValueError('Your own WiFi is filled in and these install files are public. Not packaged. '
                         'page.h is ready, so upload the sketch with the Arduino IDE instead.')
    subprocess.run(['arduino-cli', 'compile', '--fqbn', 'esp32:esp32:esp32',
                    '--jobs', '5', '--build-path', str(build), str(sketch)], check=True)
    manifest = json.loads((firmware / 'manifest.json').read_text())
    if manifest.get('new_install_prompt_erase') is not True:
        raise ValueError('Full erase must never be automatic')
    if '\\"firmware\\":\\"' + manifest['version'] + '\\"' not in source or manifest['builds'][0]['chipFamily'] != 'ESP32':
        raise ValueError('Sketch and manifest versions differ, or unexpected chip')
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
        if name == 'application.bin' and page not in blob:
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
