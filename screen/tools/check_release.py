"""Run with Python 3 from project root after Keil and USART HMI builds."""
from pathlib import Path
import hashlib, struct, re
import xml.etree.ElementTree as ET
def u(b,i):
    return struct.unpack_from('<I',b,i)[0]
h=Path('screen/CoaxCable.HMI').read_bytes()
assets={}
for n,a,l,_ in struct.iter_unpack('<16sIII',h[4:4+28*u(h,0)]):
    assets[n.rstrip(b'\0').decode()]=h[a:a+l]
page=assets['0.pa']
assert u(page,12)==10 and b'sendxy=1' in page and b'bkcmd=0' in page
assert b'baud=115200' in assets['Program.s']
assert [assets[str(i)+'.zi'][7] for i in range(3)]==[32,24,48]
app=Path('STM32/User/hmi_app.c').read_text()
controls=set(re.findall(r'set_text\("(\w+)"',app))
assert len(controls)==9
for name in controls:
    assert b'objname'.ljust(16,b'\0')+name.encode() in page
tft=Path('screen/CoaxCable.tft').read_bytes()
assert struct.unpack_from('<HH',tft,12)==(1024,600)
assert u(tft,60)==len(tft)
assert u(tft,46)==u(assets['main.HMI'],16)
proj=Path('STM32/Projects/MDK-ARM/STM32H743.uvprojx')
for node in ET.parse(proj).iter('FilePath'):
    assert (proj.parent / node.text.replace('\\','/')).is_file(),node.text
assert 'measure_demo' not in proj.read_text(encoding='utf-8-sig')
records=Path('STM32/Output/CoaxCable_HMI_Link.hex').read_text().splitlines()
assert records[-1]==':00000001FF'
base=0
image={}
for line in records:
    b=bytes.fromhex(line[1:])
    assert line.startswith(':') and len(b)==5+b[0] and sum(b)%256==0
    if b[3]==4:base=int.from_bytes(b[4:-1],'big')<<16
    elif b[3]==0:
        addr=base+int.from_bytes(b[1:3],'big')
        for i,v in enumerate(b[4:-1]):
            assert 0x08000000<=addr+i<0x08200000 and addr+i not in image
            image[addr+i]=v
    else:assert b[3] in (1,5)
raw=bytes(image[k] for k in sorted(image))
assert b'CoaxCable LM393 CAP LENGTH' in raw and b'SIMULATION' not in raw and b'TDC-TEST' not in raw
assert b'[CAP-LEN]' in raw and b'[TDC-1SHOT]' not in raw
mapping=Path('STM32/Output/CoaxCable_HMI_Link.map').read_text(errors='replace')
globals_part=mapping.split('Global Symbols',1)[1].split('Memory Map',1)[0]
assert not re.search(r'^\s+(tdc_gp22_\w+|tdc_pulse_hw_\w+|tdc_pulse_port_\w+|tdc_sync_run_\w+)\s+0x', globals_part, re.M)
assert all(n.encode() in raw for n in controls)
for line in Path('SHA256SUMS.txt').read_text().splitlines():
    digest,file=line.split('  ',1)
    assert hashlib.sha256(Path(file).read_bytes()).hexdigest()==digest,file
print('PASS: 9 controls, 3 fonts, 1024x600, TFT',len(tft),'HEX data',len(image),'bytes, SHA256 OK')
