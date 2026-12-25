#!/usr/bin/env python3
"""验证链接产物及原工程对应关系，只操作文件，不连接目标。"""
from pathlib import Path
import hashlib, json, re, subprocess, sys, tempfile, struct
import xml.etree.ElementTree as ET

base = Path(__file__).resolve().parent
stm = base.parent
build = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else base/'build/Debug'
elf = build/'Coax_10B_LM393.elf'
def tool(name, *args):
    return subprocess.check_output(['arm-none-eabi-'+name, *map(str,args)], text=True)
nm = tool('nm','-n',elf)
symbols = {}
for line in nm.splitlines():
    m = re.match(r'^([0-9a-fA-F]+)\s+(\S)\s+(\S+)$',line)
    if m: symbols[m[3]] = (int(m[1],16),m[2])
arm = (stm/'Drivers/CMSIS/Device/ST/STM32H7xx/Source/Templates/arm/startup_stm32h743xx.s').read_text()
vstart = arm.index('__Vectors       DCD')
vectors = re.findall(r'\bDCD\s+(\w+)',arm[vstart:arm.index('__Vectors_End',vstart)])
gnu = re.findall(r'^\s*\.word\s+(\w+)',(base/'startup_stm32h743xx.S').read_text(),re.M)
assert vectors == gnu and len(vectors)==166, 'Vector source order changed'
expected = []
for i,name in enumerate(vectors):
    expected.append(0 if name=='0' else symbols[name][0] | (1 if i and name!='0' else 0))
with tempfile.TemporaryDirectory(prefix='coax-elf-') as tmp:
    temp = Path(tmp)
    subprocess.run(['arm-none-eabi-objcopy','-O','binary','--only-section=.isr_vector',str(elf),str(temp/'vectors')],check=True)
    b = (temp/'vectors').read_bytes()
    assert list(struct.unpack('<'+'I'*(len(b)//4),b))==expected, 'ELF vector mismatch'
    subprocess.run(['arm-none-eabi-objcopy','-I','ihex','-O','binary',str(build/'Coax_10B_LM393.hex'),str(temp/'fromhex')],check=True)
    assert (temp/'fromhex').read_bytes()==(build/'Coax_10B_LM393.bin').read_bytes()
assert symbols['__Vectors'][0]==0x08000000
assert symbols['__StackTop'][0]%8==0
assert symbols['__StackTop'][0]-symbols['__StackLimit'][0]==0x2000
assert symbols['__HeapLimit'][0]-symbols['__HeapBase'][0]==0x2000
assert symbols['__HeapLimit'][0]<=symbols['__StackLimit'][0]
for name in ['_sdata','_edata','_sbss','_ebss','__HeapBase','__HeapLimit','__StackLimit','__StackTop']:
    assert 0x24000000<=symbols[name][0]<=0x24080000, name
assert 0x08000000<=symbols['_sidata'][0]<0x08200000
headers = tool('readelf','-lW',elf)
for line in headers.splitlines():
    if line.lstrip().startswith('LOAD '):
        cols=line.split();vaddr,paddr,filesz,memsz=map(lambda x:int(x,16),cols[2:6])
        assert any(a<=vaddr and vaddr+memsz<=b for a,b in [(0x08000000,0x08200000),(0x24000000,0x24080000)])
        if filesz: assert 0x08000000<=paddr and paddr+filesz<=0x08200000
attrs = tool('readelf','-A',elf)
assert 'Tag_ABI_VFP_args: VFP registers' in attrs
assert 'Tag_FP_arch: FPv5/FP-D16' in attrs
assert not tool('nm','-u',elf).strip(), 'Unresolved symbols'
for name in ['Reset_Handler','ExitRun0Mode','SystemInit','main','sys_stm32_clock_init','delay_init','HAL_Delay','_write','_sbrk','USART1_IRQHandler','USART2_IRQHandler','SysTick_Handler']:
    assert name in symbols and symbols[name][1].upper()=='T',name
raw = (build/'Coax_10B_LM393.bin').read_bytes()
assert b'CoaxCable LM393 CAP LENGTH' in raw and b'[CAP-LEN]' in raw
assert b'[TDC-1SHOT]' not in raw and b'SIMULATION' not in raw
assert b'raw_len=' in raw and b'piecewise' in raw, 'Missing correction diagnostics'
assert b'K_len=' in raw and b'K_cap=' in raw, 'Missing separate length and capacitance diagnostics'
# Release can inline the mm conversion into the frequency-to-length entry point.
for name in ['cap_console_init','cap_console_task','coax_hw_freq_measure',
             'cable_cal_freq_to_raw_length_mm','cable_cal_freq_to_cap_deci_pf',
             'cable_cal_correct_length_mm','cable_cal_apply_known_cap_reference','cable_cal_classify_load']:
    assert name in symbols, name
for name in symbols:
    assert not name.startswith(('tdc_gp22_', 'tdc_pulse_hw_', 'tdc_pulse_port_', 'tdc_sync_run_')), name
asm = tool('objdump','-d',elf)
assert not re.search(r'\bbkpt\s+0x0*ab\b',asm,re.I), 'Semihosting trap found'
reset = tool('objdump','-d','--disassemble=Reset_Handler',elf)
calls = [reset.index('<'+x+'>') for x in ['ExitRun0Mode','SystemInit','__libc_init_array','main']]
assert calls==sorted(calls), 'Reset call order'
project = stm/'Projects/MDK-ARM/STM32H743.uvprojx'
keil = {str((project.parent/x.text.replace('\\','/')).resolve()) for x in ET.parse(project).iter('FilePath') if x.text.lower().endswith('.c')}
db=json.loads((build/'compile_commands.json').read_text())
actual={str(Path(x['file']).resolve()) for x in db if Path(x['file']).suffix=='.c' and Path(x['file']).resolve().parent!=base}
actual.remove(str(build/'usart.c'))
actual.add(str(stm/'Drivers/SYSTEM/usart/usart.c'))
assert keil==actual, 'GCC C file list differs from Keil'
evidence={'elf':str(elf),'keil_c_files':len(keil),'vectors':len(vectors),'flash_bytes':(build/'Coax_10B_LM393.bin').stat().st_size,'static_ram_heap_stack_bytes':symbols['__StackTop'][0]-0x24000000,'stack_bytes':0x2000,'heap_bytes':0x2000,'sha256':{f.suffix:hashlib.sha256(f.read_bytes()).hexdigest() for f in [elf,build/'Coax_10B_LM393.hex',build/'Coax_10B_LM393.bin']}}
(build/'validation.json').write_text(json.dumps(evidence,indent=2)+'\n')
(build/'sections.txt').write_text(tool('readelf','-SW',elf)+headers+attrs)
(build/'reset-disassembly.txt').write_text(reset)
print(json.dumps(evidence,indent=2))
print('PASS: LM393 CAP-LEN, no GP22 acquisition, Keil C list, 166 vectors, Flash/AXI bounds, heap/stack, hard FPU ABI, startup calls, syscall symbols, HEX/BIN')
