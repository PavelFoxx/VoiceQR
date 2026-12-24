"""Small offline CLI and ctypes binding used by integration tests."""
import argparse, ctypes as C, os, wave
from pathlib import Path
from PIL import Image
ROOT = Path(__file__).resolve().parents[1]
lib = C.CDLL(os.getenv('VOICEQR_LIB', str(ROOT/'.work/mac/libvoiceqr.dylib')))
class Info(C.Structure):
    _fields_ = [('mode',C.c_int),('samples',C.c_int),('header',C.c_int),('size',C.c_int),
                ('timestamp',C.c_uint32),('title',C.c_char*97)]
def check(n):
    if n<=0: raise ValueError(f'VoiceQR Core error {n}')
    return n
def read_wav(path):
    with wave.open(str(path),'rb') as src:
        if (src.getnchannels(),src.getsampwidth(),src.getframerate())!=(1,2,8000):
            raise ValueError('Expected PCM16, mono, 8000 Hz')
        return src.readframes(src.getnframes())
def write_wav(path,pcm):
    with wave.open(str(path),'wb') as dst:
        dst.setparams((1,2,8000,0,'NONE','not compressed'))
        dst.writeframes(pcm)
def encode(pcm,mode=1300,title='',stamp=0):
    data=C.create_string_buffer(262144)
    n=check(lib.vq_encode(pcm,len(pcm)//2,mode,title.encode(),stamp,data,len(data)))
    return data.raw[:n]
def inspect(data):
    info=Info()
    check(lib.vq_inspect(data,len(data),C.byref(info)))
    return info
def decode(data):
    info=inspect(data)
    pcm=C.create_string_buffer(info.samples*2)
    assert check(lib.vq_decode(data,len(data),pcm,info.samples))==info.samples
    return pcm.raw
def symbol(data,c=8,v=0,e=3,scale=None):
    if not v: v=next((x for x in range(1,33) if lib.vq_capacity(c,x,e)>=len(data)),0)
    if not v: raise ValueError('Message is too long for a single symbol')
    if not 1 <= v <= 124: raise ValueError('Version must be 1..124')
    if scale is None: scale = 4 if v > 32 else 8
    w=(520 if v == 124 else v*4+25)*scale
    rgba=C.create_string_buffer(w*w*4)
    check(lib.vq_symbol(data,len(data),c,v,e,scale,rgba,len(rgba)))
    return Image.frombytes('RGBA',(w,w),rgba.raw).convert('RGB')
def scan(im):
    w,h=im.size
    out=C.create_string_buffer(262144)
    n=check(lib.vq_scan_document(im.convert('RGBA').tobytes(),w,h,w*4,out,len(out)))
    return out.raw[:n]
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('source',type=Path)
    p.add_argument('target',type=Path)
    p.add_argument('--mode',type=int,default=1300)
    p.add_argument('--colors',type=int,default=8,choices=(4,8,16,32,64,128,256))
    p.add_argument('--version',type=int,default=0)
    p.add_argument('--ecc',type=int,default=3)
    p.add_argument('--title',default='')
    args=p.parse_args()
    if args.source.suffix.lower()=='.wav':
        data=encode(read_wav(args.source),args.mode,args.title)
        im=symbol(data,args.colors,args.version,args.ecc)
        im.save(args.target,format='PNG')
        if scan(Image.open(args.target))!=data: raise ValueError('Verification failed')
    else:
        data=scan(Image.open(args.source))
        write_wav(args.target,decode(data))
    info=inspect(data)
    print(info.title.decode(), info.samples/8000,'s',info.mode,'bit/s',info.size,'bytes, header',info.header)
