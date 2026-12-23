"""Non-default higher-capacity formats, never used to choose a Studio profile."""
import ctypes as C
from voiceqr import *
import random
folder=ROOT/'tests/fixtures'
report=[]
for colors in (16,32,64):
    ok=0
    for v in (10,22,32):
        n=lib.vq_capacity(colors,v,1)
        data=random.Random(colors+v).randbytes(n)
        try:
            ok+=int(scan(symbol(data,colors,v,1))==data)
        except ValueError:pass
    report.append(f'{colors} colors: {ok}/3')
pcm=read_wav(folder/'story.wav')*20
data=encode(pcm,700,'10 минут · тест',1797970000)
cap=lib.vq_capacity(8,32,1)
parts=(len(data)+cap-29)//(cap-28)
side=C.c_int();pitch=C.c_int()
check(lib.vq_sheet_layout(parts,C.byref(side),C.byref(pitch)))
tile=153*pitch.value
sheet=Image.new('RGB',(side.value*tile,)*2,'white')
for i in range(parts):
    buf=C.create_string_buffer(cap)
    n=check(lib.vq_split(data,len(data),C.c_uint64(2649301772),i,cap,buf,cap))
    img=symbol(buf.raw[:n],8,32,1,pitch.value)
    sheet.paste(img,(i%side.value*tile,i//side.value*tile))
sheet.save(folder/'ten-minutes.png')
recovered=scan(Image.open(folder/'ten-minutes.png'))
assert data==recovered and len(decode(recovered))==len(pcm)
report.append(f'{len(pcm)/16000} s, {parts} parts, {sheet.width}px, {len(data)} bytes')
(ROOT/'docs/EXPERIMENTS.txt').write_text('\n'.join(report)+'\n')
print(report)
