#!/usr/bin/env python3
# 按原 PowerShell 测试的源码组合编译，本机程序仅输出到独立 build/host。
from pathlib import Path
import subprocess,json,datetime,hashlib
root=Path(__file__).resolve().parents[2]
out=Path(__file__).resolve().parent/'build/host';out.mkdir(parents=True,exist_ok=True)
tests=root/'STM32/Tests';user=root/'STM32/User'
spec={
 'test_hmi_app':['fpga_spi_link.c','cable_meter.c','cable_cal.c','cap_console.c','tdc_pulse_test.c','tdc_gp22.c'],
 'test_fpga_spi_link':['fpga_spi_link.c'],
 'test_cable_cal':['cable_cal.c'],
 'test_tdc_gp22':['tdc_gp22.c'],
 'test_tdc_pulse_test':['tdc_pulse_test.c','tdc_gp22.c']}
result={'date':datetime.datetime.now().astimezone().isoformat(),'compiler':subprocess.check_output(['clang','--version'],text=True).splitlines()[0],'tests':[]}
for name,extra in spec.items():
 cmd=['clang','-std=c99','-Wall','-Wextra','-Werror',*(['-DCOAX_HOST_TEST'] if name in ('test_hmi_app','test_fpga_spi_link') else []),'-I',str(tests/'stubs'),str(tests/(name+'.c')),*[str(user/n) for n in extra],'-lm','-o',str(out/name)]
 p=subprocess.run(cmd,text=True,capture_output=True)
 record={'name':name,'command':cmd,'compile_exit':p.returncode}
 text='$ '+' '.join(cmd)+'\n'+p.stdout+p.stderr
 if p.returncode==0:
  r=subprocess.run([str(out/name)],text=True,capture_output=True,timeout=30)
  record.update(run_exit=r.returncode,output=r.stdout+r.stderr)
  text+='\n'+r.stdout+r.stderr
 (out/(name+'.log')).write_text(text)
 result['tests'].append(record)
 print(name,'compile',p.returncode,'run',record.get('run_exit'),'result',record.get('output',p.stderr)[-230:])
(out/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
if any(x['compile_exit'] or x.get('run_exit',1) for x in result['tests']): raise SystemExit(1)
