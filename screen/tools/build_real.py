"""Build X5 real measurement page. Run at repository root, then compile in USART HMI 1.68.1.
Format notes: https://github.com/eseverson/nextion-hmi/tree/main/findings
"""
from PIL import Image,ImageFont,ImageDraw
import io
import struct,pathlib
from pathlib import Path
def read(p):
 d=Path(p).read_bytes()
 return {n.split(b'\0')[0].decode('gbk'):d[a:a+l] for n,a,l,k in struct.iter_unpack('<16sIII',d[4:4+28*int.from_bytes(d[:4],'little')])}
s=read('screen/CoaxCable.HMI')
t=s
u=lambda d,i:struct.unpack_from('<I',d,i)[0]
def parts(v):
 for i in range(u(v,12)):
  a,l,k=struct.unpack_from('<III',v,56+12*i)
  b=v[56+a:56+a+l];r=[]
  while b:
   n=u(b,0);r.append(b[4:4+n]);b=b[4+n:]
  yield r
def crc(data,step=1,c=0xffffffff):
 for i in range(0,len(data),step):
  c^=int.from_bytes(data[i:i+step],'little')
  for j in range(32): c=((c<<1)^(0x04c11db7 if c>>31 else 0))&0xffffffff
 return c

p=lambda n:struct.pack('<I',n)
root=Path('screen')
bg=Image.new('RGB',(1024,600),'#edf3fa')
draw=ImageDraw.Draw(bg)
def text(x,y,v,size,color,bold=False):
 f=ImageFont.truetype('C:/Windows/Fonts/msyh'+('bd' if bold else '')+'.ttc',size)
 draw.text((x,y),v,font=f,fill=color,anchor='mm')
draw.rectangle((0,0,1024,79),fill='#102c4b')
text(512,38,'同轴电缆长度与终端负载检测装置',34,'white',True)
for x,top,low in [(32,'工作状态','电缆长度'),(360,'负载类型','负载参数'),(688,'校准状态','开路电容')]:
 for y,h,label in [(100,100,top),(216,132,low)]:
  draw.rounded_rectangle((x,y,x+303,y+h-1),14,fill='white',outline='#d4dfec')
  text(x+152,y+25,label,22,'#465d77')
draw.rounded_rectangle((32,364,991,425),12,fill='white')
text(130,395,'往返时间',22,'#465d77')
text(650,395,'有效样本',22,'#465d77')
draw.line((523,378,523,411),fill='#cddcec',width=2)
for x,label,fill,col in [(32,'长度检测','#1759cb','white'),(360,'负载检测','#087676','white'),(688,'校准','white','#1759cb')]:
 draw.rounded_rectangle((x,448,x+303,523),13,fill=fill,outline=col if x==688 else fill,width=2)
 text(x+152,484,label,30,col,True)
draw.rounded_rectangle((32,542,991,585),9,fill='white')
# Physical pixels, inclusive end coordinates. Font 0/1/2 = 32/24/48.
fields=[
 ('tState',44,145,280,46,0,'待机',0x116c),
 ('tType',372,145,280,46,0,'--',0x116c),
 ('tCal',700,145,280,46,0,'未校准',0x9000),
 ('tLen',38,266,292,68,2,'-- cm',0x1299),
 ('tLoad',372,266,280,68,0,'--',0x116c),
 ('tCap',700,266,280,68,0,'-- pF',0x116c),
 ('tTime',205,372,300,46,0,'-- ns',0x116c),
 ('tCount',733,372,224,46,0,'--',0x116c),
 ('tMsg',42,546,940,36,1,'等待主控连接',0x116c)]
def block(r):
 return b''.join(p(len(a))+a for a in r)
page=next(parts(s['0.pa']))
items=[block(page[:29]+[b'codesload-0',b'codesloadend-2',b'bkcmd=0',b'sendxy=1',b'codesdown-0',b'codesup-0',b'codesunload-0',b''])]
template=list(parts(t['0.pa']))[1]
for i,(n,x,y,w,h,font,txt,color) in enumerate(fields,1):
 vals=dict(id=i,objname=n,x=x,y=y,w=w,h=h,endx=x+w-1,endy=y+h-1,font=font,txt=txt,pco=color,bco=65535,txt_maxl=96 if n=='tMsg' else 28)
 r=template[:]
 for j in range(1,40):
  k=r[j][:16].strip(b'\0').decode()
  if k in vals:
   z=vals[k];r[j]=r[j][:16]+(z.encode('gbk') if isinstance(z,str) else z.to_bytes(len(r[j])-16,'little'))
 items.append(block(r))
a=bytearray(s['0.pa'][:56]);a[12:16]=p(len(items));off=len(items)*12
for b in items:
 a+=p(off)+p(len(b))+p(0);off+=len(b)
a+=b''.join(items);a[4:8]=p(len(a));a[:4]=p(crc(a[4:]+a[4:8]+a[12:16]+a[20:22]))
files={k:t[k] for k in ['0.zi','1.zi','2.zi']}
for k,fmt,pos in [('0.is','PNG',27),('0.i','JPEG',44)]:
 f=io.BytesIO();bg.save(f,fmt,quality=100,subsampling=0)
 b=bytearray(s[k][:pos])+f.getvalue();b[16:20]=p(len(b)-(27 if pos==27 else 24));files[k]=b
files['Program.s']=t['Program.s'];files['0.pa']=a
m=bytearray(s['main.HMI'][:96])
for k in ['0.zi','1.zi','2.zi','0.i','0.pa']:
 m+=struct.pack('<8s8s',k.split('.')[1].encode(),k.encode())
m[28:32]=p(5);m[:4]=p(crc(m[4:]+m[16:20]+m[4:8]+m[10:11]+m[14:15]))
files={'main.HMI':m,**files}
head=p(len(files));data=bytearray(0x700000);data[0x380000:0x380004]=b'\xff'*4;data[-8:]=b'ver21234'
for k,v in files.items():
 head+=struct.pack('<16sIII',k.encode(),len(data),len(v),0x113d000)
 data+=v
head+=p(crc(head+b'ADEC',4))
for i in (0,0x80000):data[i:i+len(head)]=head
(root/'CoaxCable.HMI').write_bytes(data)
for n,x,y,w,h,font,txt,color in fields:
 text(x+w//2,y+h//2,txt,[32,24,48][font],'#165193' if n=='tLen' else '#153653')
bg.save(root/'preview_idle.png')

