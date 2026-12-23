import io,time,random,statistics,json,platform,sys
from PIL import ImageEnhance,ImageFilter
from voiceqr import *
def variants(src):
    yield 'PNG',src
    yield 'Яркость 68%',ImageEnhance.Brightness(src).enhance(.68)
    yield 'Контраст 72%',ImageEnhance.Contrast(src).enhance(.72)
    r,g,b=src.split()
    yield 'Баланс белого',Image.merge('RGB',(r,g.point(lambda x:int(x*.88)),b.point(lambda x:int(x*.67))))
    yield '90°',src.transpose(Image.Transpose.ROTATE_90)
    yield 'Поворот 12°',src.rotate(12,resample=Image.Resampling.BICUBIC,expand=True,fillcolor='white')
    yield 'Перспектива',src.transform(src.size,Image.Transform.PERSPECTIVE,(1.06,.025,-.03*src.width,.015,1.08,-.035*src.width,.042/src.width,.01/src.width),Image.Resampling.BILINEAR,fillcolor='white')
    yield 'Размытие σ1.2',src.filter(ImageFilter.GaussianBlur(1.2))
    yield 'Разрешение 50%',src.resize((src.width//2,src.height//2),Image.Resampling.LANCZOS)
    temp=io.BytesIO()
    src.save(temp,format='JPEG',quality=78)
    yield 'JPEG 78',Image.open(temp)
def sweep():
    rng=random.Random(741)
    count=0;bad=[]
    for c in (4,8):
        for v in range(1,33):
            for e in range(1,11):
                n=lib.vq_capacity(c,v,e)
                data=rng.randbytes(n)
                try:
                    im=symbol(data,c,v,e)
                    if scan(im)!=data:raise ValueError('bytes')
                    count+=1
                except ValueError as ex:bad.append([c,v,e,n,str(ex)])
            print(c,v,count,len(bad),flush=True)
    (ROOT/'docs/BOUNDARIES.json').write_text(json.dumps(dict(passed=count,failures=bad),indent=2))
    assert not bad,bad
def bench():
    src=read_wav(ROOT/'tests/fixtures/story.wav')*2
    table=[]; details=[]
    for c,e,v in [(4,5,32),(8,3,24),(8,3,32),(8,1,32)]:
        cap=lib.vq_capacity(c,v,e)
        for rate in (700,1300,1600,2400,3200):
            n=lib.vq_max_samples(rate,cap-19)
            start=time.perf_counter()
            data=encode(src[:n*2],rate)
            im=symbol(data,c,v,e)
            tmp=io.BytesIO();im.save(tmp,format='PNG');tmp.seek(0)
            mid=time.perf_counter()
            png=Image.open(tmp); restored=scan(png)
            assert restored==data and len(decode(restored))==2*n
            end=time.perf_counter()
            results={}
            for name,img in variants(png):
                try:results[name]='✓' if scan(img)==data else '×'
                except ValueError:results[name]='×'
            pct=sum(x=='✓' for x in results.values())*10
            side=v*4+17
            table.append(f'|{rate}|{side}²|{c}|{e}|{cap}|{n/8000:.2f}|{(mid-start)*1000:.0f}|{(end-mid)*1000:.0f}|{pct}%|')
            details.append(f'|{rate} · {side}² · {c} · {e}|'+'|'.join(results.values())+'|')
            print(table[-1],flush=True)
    desc='''# Измерения VoiceQR

Intel Mac, macOS '''+platform.mac_ver()[0]+''', оптимизированная сборка CMake. В каждом опыте взят фрагмент синтезированной русской речи до последнего полного кадра. Только базовый заголовок 19 Б. Дата и название сокращают доступное время. Ёмкость указана для двоичного контейнера целиком. Время одного прогона включает Codec2, JAB и запись или чтение PNG в памяти через Pillow. Время меняется с нагрузкой Mac.

|бит/с|Матрица|Цвета|ECC|Байт|Секунды|Кодирование, мс|Чтение, мс|Успех|
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
'''
    desc+='\n'.join(table)+'\n\n## Синтетические искажения\n\nУспех означает побайтовое совпадение. По одному изображению каждого типа на строку, всего 10 на конфигурацию. Каналы баланса белого R/G/B умножены на 1/0,88/0,67. Параметры всех преобразований в tests/benchmarks/run.py. Это ограниченный набор цифровых испытаний. Оценивать по нему вероятность успешного сканирования бумаги нельзя.\n\n'
    desc+='|Режим · сетка · цвета · ECC|'+'|'.join(results)+'|\n|---|'+'---:|'*len(results)+'\n'+'\n'.join(details)+'\n'
    (ROOT/'docs/BENCHMARK.md').write_text(desc)
if __name__=='__main__':
    sweep() if '--sweep' in sys.argv else bench()
