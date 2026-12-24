"""Build-time vector mark, plus an ephemeral synthetic skin for exercising AppKit."""
from pathlib import Path
import base64
import json
import struct
import sys
import zlib

def png(width):
    def chunk(name,body):
        return struct.pack('>I',len(body)) + name + body + struct.pack('>I',zlib.crc32(name+body))
    def pixel(x,y):
        # Rounded blue tile and the quick-office lightning glyph.
        if max(0,abs(x-50)-26)**2 + max(0,abs(y-50)-26)**2 > 16**2:
            return (0,0,0,0)
        if ((21 <= y < 50 and 58-(y-21)*.88 <= x <= 61-(y-21)*.24)
            or (49 <= y <= 54 and 30 <= x <= 70)
            or (54 < y <= 79 and 46-(y-54)*.25 <= x <= 69-(y-54)*1.08)):
            return (255,255,255,255)
        return (max(24,int(95-.75*y)),max(88,int(188-y)),249,255)
    rows=bytearray()
    for y in range(width):
        rows.append(0)
        for x in range(width):
            rows.extend(pixel((x+.5)*100/width,(y+.5)*100/width))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>2I5B',width,width,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b'')

if __name__=='__main__':
    work=Path(sys.argv[1])
    icons=work/'Office.iconset'
    for n in [16,32,128,256,512]:
        for ratio,suffix in [(1,''),(2,'@2x')]:
            (icons/f'icon_{n}x{n}{suffix}.png').write_bytes(png(n*ratio))
    role=work/'Roles'
    role.mkdir()
    parts='helmet glance happy cap sip sleep jacket upperArm forearm trouser boot glove wavePalm cup blink smile focus turn purse press grip'.split()
    fixture=base64.b64encode(png(128)).decode()
    for name in ('Desk','Standing'):
        (role/(name+'.role')).write_text(json.dumps(dict(formatVersion=2,renderStyle='pilot',
            partTextureOptions={'deskPose':name=='Desk'},partTextures=dict.fromkeys(parts,fixture))))
