from voiceqr import *
import subprocess
expected=(ROOT/'tests/fixtures/studio.vqr').read_bytes()
for i,cm in enumerate((3,5,10,15,20),1):
    target=ROOT/'.work'/f'proof-{i}'
    subprocess.run(['pdftoppm','-f',str(i),'-l',str(i),'-singlefile','-r','300','-png',str(ROOT/'artifacts/VoiceQR-Print.pdf'),str(target)],check=True)
    im=Image.open(target.with_suffix('.png'))
    w,h=im.size
    radius=round(300*cm/2.54/2)
    roi=im.crop((w//2-radius,h//2-radius,w//2+radius,h//2+radius))
    result=scan(roi)
    assert result==expected
    print(cm,'cm',roi.size,'OK')
