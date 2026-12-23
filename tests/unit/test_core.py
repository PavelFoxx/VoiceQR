import os,random,struct,unittest,zlib
from voiceqr import *
class VoiceTests(unittest.TestCase):
    def test_frames(self):
        for rate in (700,1300,1600,2400,3200):
            frame=160 if rate>=2400 else 320
            for n in (1,frame-1,frame,frame+1,2*frame,7*frame,8001):
                data=encode(os.urandom(n*2),rate)
                self.assertEqual(len(data),19+((n+frame-1)//frame*frame*rate//8000+7)//8)
                self.assertEqual(len(decode(data)),n*2)
                self.assertEqual(zlib.crc32(data[:15]+data[19:]),struct.unpack('<I',data[15:19])[0])
    def test_corruption(self):
        data=encode(bytes(2020),700,'Привет',1600000000)
        self.assertEqual(inspect(data).title.decode(),'Привет')
        for n in range(len(data)):
            self.assertLess(lib.vq_inspect(data,n,None),0)
            changed=data[:n]+bytes([data[n]^128])+data[n+1:]
            self.assertLess(lib.vq_inspect(changed,len(data),None),0)
        self.assertLess(lib.vq_inspect(data,262145,None),0)
        for offset in (7,11,19,21):
            changed=bytearray(data)
            changed[offset:offset+4]=b'\xff'*4
            changed[15:19]=struct.pack('<I',zlib.crc32(changed[:15]+changed[19:]))
            self.assertLess(lib.vq_inspect(bytes(changed),len(changed),None),0)
        self.assertLess(lib.vq_header(b'x'*97,0),0)
    def test_multipart(self):
        data=encode(read_wav(ROOT/'tests/fixtures/story.wav'),3200)
        parts=[]
        buf=C.create_string_buffer(1024)
        for i in range((len(data)+995)//996):
            n=check(lib.vq_split(data,len(data),C.c_uint64(928244415432),i,1024,buf,len(buf)))
            parts.append(buf.raw[:n])
        out=C.create_string_buffer(262144)
        for bad in (parts[1:]+parts[:1],parts[:-1],parts+[parts[-1]],parts[:1]*len(parts)):
            s=b''.join(bad)
            self.assertLess(lib.vq_join(s,len(s),out,len(out)),0)
        s=b''.join(parts)
        n=check(lib.vq_join(s,len(s),out,len(out)))
        self.assertEqual(out.raw[:n],data)
    def test_golden_png(self):
        im=Image.open(ROOT/'tests/fixtures/studio.png')
        data=scan(im)
        self.assertEqual(data,(ROOT/'tests/fixtures/studio.vqr').read_bytes())
        self.assertEqual(len(decode(data)),480000)
    def test_invalid_images(self):
        for c in ('black','white','gray','red'):
            with self.assertRaises(ValueError):scan(Image.new('RGB',(480,480),c))
        for dim in (51,72,256,540):
            with self.assertRaises(ValueError):scan(Image.frombytes('RGB',(dim,dim),os.urandom(dim*dim*3)))
    def test_binary(self):
        for colors in (4,8):
            for n in [1,15,16,256]:
                blob=bytes(range(n))
                self.assertEqual(scan(symbol(blob,colors,14,3)),blob)
    def test_maximum(self):
        for colors in (4,8):
            for ecc in (1,3,5):
                cap=lib.vq_capacity(colors,32,ecc)
                count=lib.vq_max_samples(700,cap-19)
                self.assertLessEqual(lib.vq_audio_bytes(700,count)+19,cap)
                self.assertGreater(lib.vq_audio_bytes(700,count+1)+19,cap)
                payload=random.Random(colors+ecc).randbytes(cap)
                self.assertEqual(scan(symbol(payload,colors,32,ecc)),payload)
                with self.assertRaises(ValueError):symbol(payload+b'0',colors,32,ecc)
if __name__=='__main__':unittest.main(verbosity=2)
