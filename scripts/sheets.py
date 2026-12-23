from pathlib import Path
from reportlab.pdfgen import canvas
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.pagesizes import A4
from reportlab.lib.units import cm
from reportlab.lib.colors import HexColor
from PIL import Image
root=Path(__file__).resolve().parents[1]
for name,file in (('Text','Arial.ttf'),('Bold','Arial Bold.ttf')):
    pdfmetrics.registerFont(TTFont(name,'/System/Library/Fonts/Supplemental/'+file))
out=canvas.Canvas(str(root/'artifacts/VoiceQR-Print.pdf'),pagesize=A4,pageCompression=1)
out.setTitle('VoiceQR • Проверка цветной печати')
w,h=A4
im=Image.open(root/'tests/fixtures/studio.png').convert('RGB')
side=im.width//8
for num,size in enumerate((3,5,10,15,20),1):
    out.setFillColor(HexColor('#202744'));out.setFont('Bold',18)
    out.drawString(1.5*cm,h-1.6*cm,'VoiceQR')
    out.setFont('Text',11);out.drawRightString(w-1.5*cm,h-1.6*cm,'Проверка сканирования     /     %02d    из    05'%num)
    out.setStrokeColor(HexColor('#ABB5D0'));out.line(1.5*cm,h-2.1*cm,w-1.5*cm,h-2.1*cm)
    out.setFillColor(HexColor('#3549BD'));out.setFont('Bold',21)
    out.drawString(1.5*cm,h-3.25*cm,'Голос на бумаге   /   %d см'%size)
    out.setFont('Text',11);out.setFillColor(HexColor('#202744'))
    out.drawString(1.5*cm,h-4*cm,'30 секунд     •     700C     •     8 цветов     •     ECC 3     •     117 × 117 ячеек')
    out.drawImage(str(root/'tests/fixtures/studio.png'),(w-size*cm)/2,(h-size*cm)/2,size*cm,size*cm,mask=None)
    out.setFont('Bold',11);out.drawString(1.5*cm,3.8*cm,'Печатайте в цвете на A4 при масштабе 100 %.')
    out.setFont('Text',10)
    out.drawString(1.5*cm,3.15*cm,'Размер учитывает белую рамку. Контрольная линия справа должна быть ровно 5 см.')
    out.drawString(1.5*cm,2.25*cm,'Засеките время от наведения камеры до появления плеера.')
    out.setStrokeColor(HexColor('#202744'));out.setLineWidth(0.65)
    left=w-6.5*cm
    out.line(left,2.35*cm,left+5*cm,2.35*cm)
    for k in range(6):out.line(left+k*cm,2.22*cm,left+k*cm,2.48*cm)
    out.setFont('Text',10);out.drawString(1.5*cm,1.35*cm,'Свет ___________________      Угол _________       Камера ____________       Время ___________')
    out.showPage()
out.save()
