import json, math, random, shutil, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter
import numpy as np

root = Path(__file__).resolve().parents[1]
demo = root / 'demo-data'
assets = demo / 'assets'
fixtures = demo / 'fixtures' / 'app_wall'
for d in (assets, fixtures):
    d.mkdir(parents=True, exist_ok=True)
steam = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(r'D:\07_Game\Steam\steamall\steamapps\workshop\content\431960')

def save_preview(img, name, size=(1280, 720)):
    img = img.convert('RGB').resize(size, Image.LANCZOS)
    p = assets / name
    img.save(p, quality=92)
    return str(p)

# --- Aurora image wallpaper ---
W, H = 1920, 1080
rng = np.random.default_rng(17)
yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
t = yy / H
col = np.zeros((H, W, 3), dtype=np.float32)
col[..., 0] = 8 + 9*(1-t) + 8*(xx/W)
col[..., 1] = 15 + 28*(1-t) + 18*np.exp(-((xx/W-0.7)**2)/0.12)
col[..., 2] = 32 + 46*(1-t)
for i in range(8):
    x0 = 0.10 + i*0.09 + 0.03*math.sin(i*2.1)
    y0 = 0.30 + 0.08*math.sin(i*1.4+0.8)
    band = np.exp(-(((xx/W - x0 - 0.045*np.sin(yy/H*8 + i)))**2) / (0.012 + 0.004*i)) * np.exp(-((yy/H - y0)**2) / 0.085)
    hue = i / 7
    col[..., 0] += band * (18 + 55*hue)
    col[..., 1] += band * (255 - 80*hue)
    col[..., 2] += band * (160 + 70*(1-hue))
arr = np.clip(col, 0, 255).astype(np.uint8)
img = Image.fromarray(arr, 'RGB').filter(ImageFilter.GaussianBlur(2.0))
d = ImageDraw.Draw(img, 'RGBA')
random.seed(23)
for _ in range(380):
    x = random.randrange(W); y = random.randrange(int(H*0.62)); r = random.choice([1,1,1,2])
    a = random.randrange(70, 200)
    d.ellipse([x-r, y-r, x+r, y+r], fill=(225, 245, 255, a))
# layered mountains
def mountain(base_y, amp, color, seed):
    pts=[(0,H)]; rr=random.Random(seed)
    y=base_y
    for x in range(0, W+40, 40):
        y += rr.uniform(-amp, amp); y=min(max(y, base_y-150), base_y+90)
        pts.append((x, y))
    pts += [(W,H)]; d.polygon(pts, fill=color)
mountain(820, 45, (10, 20, 37, 235), 4)
mountain(900, 38, (8, 16, 29, 250), 8)
mountain(975, 26, (5, 10, 19, 255), 12)
# still lake reflection strip
d.rectangle([0, 1012, W, H], fill=(5, 10, 19, 255))
for i in range(26):
    y = 1018 + i*2; x0 = int(W*0.16 + i*21); w = int(W*0.6 - i*26)
    d.line([(x0, y), (x0+w, y)], fill=(70, 190+int(i*2), 170, 35), width=1)
aurora_path = assets / 'aurora.png'
img.save(aurora_path)
aurora_prev = save_preview(img, 'aurora_preview.jpg')

# --- Animated ferns / particles GIF ---
w, h = 640, 360
frames = []
base = Image.new('RGB', (w, h), (5, 11, 18))
# background
bgpix = np.zeros((h, w, 3), np.float32)
gy, gx = np.mgrid[0:h, 0:w].astype(np.float32)
bgpix[...,0] = 4 + 6*(gx/w); bgpix[...,1] = 12 + 16*(gy/h); bgpix[...,2] = 18 + 20*(gy/h)
bg = Image.fromarray(np.clip(bgpix,0,255).astype(np.uint8), 'RGB')
rr = random.Random(8)
pstars = [(rr.randrange(w), rr.randrange(h), rr.choice([1,1,2])) for _ in range(90)]
for f in range(28):
    im = bg.copy(); dr = ImageDraw.Draw(im, 'RGBA')
    for x,y,r in pstars:
        dr.ellipse([x-r, y-r, x+r, y+r], fill=(170, 225, 200, 110))
    for i in range(18):
        ang = i*0.7 + f*0.085
        cx = w*0.5 + math.sin(ang*0.8)*w*0.30 + math.sin(i*1.7)*40
        cy = h*0.58 + math.cos(ang*1.1)*h*0.20 + math.cos(i*0.9)*20
        r = 20 + 12*math.sin(i*1.3 + f*0.1)
        col = (int(70+80*math.sin(i)), int(190+50*math.cos(i*1.2)), int(150+70*math.sin(i*0.6)))
        dr.ellipse([cx-r*1.4, cy-r*1.4, cx+r*1.4, cy+r*1.4], fill=(*col, 26))
        dr.ellipse([cx-r*0.8, cy-r*0.8, cx+r*0.8, cy+r*0.8], fill=(*col, 70))
    glow = im.filter(ImageFilter.GaussianBlur(2.2))
    frames.append(Image.blend(im, glow, 0.45))
gif_path = assets / 'lumen_forest.gif'
frames[0].save(gif_path, save_all=True, append_images=frames[1:], duration=80, loop=0, optimize=True)
gif_prev = save_preview(frames[8], 'lumen_forest_preview.jpg')

# --- Web wallpaper page + matching preview ---
webdir = assets / 'tide'
webdir.mkdir(exist_ok=True)
html = '''<!doctype html>
<html><head><meta charset="utf-8"><title>Tidal Flow</title>
<style>html,body{margin:0;width:100%;height:100%;overflow:hidden;background:#04121b}canvas{width:100%;height:100%;display:block}</style>
</head><body><canvas id="c"></canvas><script>
const c=document.getElementById('c'),g=c.getContext('2d');let t=0;
function draw(){c.width=innerWidth;c.height=innerHeight;const w=c.width,h=c.height;
const bg=g.createLinearGradient(0,0,w,h);bg.addColorStop(0,'#04111c');bg.addColorStop(.6,'#072430');bg.addColorStop(1,'#041016');g.fillStyle=bg;g.fillRect(0,0,w,h);
for(let i=0;i<10;i++){const cx=w*(.5+.36*Math.sin(t*.35+i*.71)),cy=h*(.5+.3*Math.cos(t*.27+i*1.13)),r=h*(.23+.1*Math.sin(t*.5+i));
const rg=g.createRadialGradient(cx,cy,0,cx,cy,r*1.8);rg.addColorStop(0,`hsla(${172+i*7},82%,58%,.22)`);rg.addColorStop(1,'hsla(180,80%,40%,0)');g.fillStyle=rg;g.fillRect(0,0,w,h);}
g.lineWidth=1.14;for(let k=0;k<7;k++){g.beginPath();for(let x=-40;x<=w+40;x+=12){const y=h*(.5+.08*k)+Math.sin(x*.006+t*1.1+k*.8)*h*.055+Math.sin(x*.013-t*.6+k*.3)*h*.022;x===-40?g.moveTo(x,y):g.lineTo(x,y);}g.strokeStyle=`hsla(${168+k*4},82%,${64-k*3}%,${.34-k*.025})`;g.stroke();}
t+=.016;requestAnimationFrame(draw);}draw();
</script></body></html>'''
(webdir / 'index.html').write_text(html, encoding='utf-8')
# preview from canvas-like art
w2,h2=1280,720
py_,px_=np.mgrid[0:h2,0:w2].astype(np.float32)
arr=np.zeros((h2,w2,3),np.float32); arr[...,0]=4+5*(px_/w2); arr[...,1]=14+16*(py_/h2); arr[...,2]=20+20*(py_/h2)
for i in range(8):
    cx=0.5+0.28*math.sin(i*.7+.2); cy=0.5+0.2*math.cos(i*1.1); r=0.20+0.08*math.sin(i*.9)
    dist=np.sqrt(((px_/w2-cx))**2 + ((py_/h2-cy)*1.8)**2)
    band=np.exp(-((dist-r)**2)/0.015)
    arr[...,0]+=band*(18+20*i/8); arr[...,1]+=band*95; arr[...,2]+=band*90
tide_prev = save_preview(Image.fromarray(np.clip(arr,0,255).astype(np.uint8),'RGB').filter(ImageFilter.GaussianBlur(1.2)), 'tide_preview.jpg')

# --- App fixture (never executed) ---
app_preview = Image.new('RGB', (1280, 720), (18, 10, 14))
ad = ImageDraw.Draw(app_preview)
for y in range(720):
    ad.line([(0,y),(1280,y)], fill=(18+int(40*y/720), 10, 16+int(18*y/720)))
ad.rounded_rectangle([430, 240, 850, 480], radius=36, outline=(255, 128, 128), width=8)
ad.text((565, 322), 'UNTRUSTED', fill=(255, 178, 178))
app_prev = save_preview(app_preview, 'blocked_preview.jpg')
payload = bytearray(512); payload[0:2]=b'MZ'; payload[0x3c]=0x40; payload[64:68]=b'PE\0\0'
(fixtures / 'payload.exe').write_bytes(payload)
(fixtures / 'project.json').write_text(json.dumps({'title':'未知程序','type':'application','file':'payload.exe','preview':'../assets/blocked_preview.jpg'}, ensure_ascii=False), encoding='utf-8')

# clean stale preview files for fixtures
dummy_exe = fixtures / 'payload.exe'

now='2026-12-16T20:30:00Z'
def report(level, score, findings, files, size, flagged=None):
    return {'level': level, 'score': score, 'findings': findings, 'filesScanned': files, 'bytesScanned': float(size), 'scannedAt': now, 'defender': 'not_scanned', 'defenderMessage': '', 'flaggedFiles': flagged or []}
def info(title, detail): return {'severity':'info','title':title,'detail':detail,'file':''}
def warn(title, detail, file=''): return {'severity':'warn','title':title,'detail':detail,'file':file}
def danger(title, detail, file=''): return {'severity':'danger','title':title,'detail':detail,'file':file}

def stat_dir(p):
    files=[x for x in Path(p).rglob('*') if x.is_file()]
    return len(files), sum(x.stat().st_size for x in files)

items=[]
# Real safe scene
p115 = steam / '1155728109'
if p115.exists():
    n, sz = stat_dir(p115)
    items.append({'key':'steam:1155728109','title':'Anime girl drinking coffee','kind':'scene','source':'steam','workshopId':'1155728109','targetPath':str(p115),'previewPath':str(p115/'preview.jpg'),'scanRoot':str(p115),'sizeBytes':float(sz),'fileCount':n,'report':report('safe',0,[info('场景在独立渲染进程中运行','工作进程不提供系统命令或文件写入接口；音频输出已关闭。')],n,sz)})
# Real safe video
p300 = steam / '3002317425'
if p300.exists():
    n, sz = stat_dir(p300)
    items.append({'key':'steam:3002317425','title':'青蓝','kind':'video','source':'steam','workshopId':'3002317425','targetPath':str(p300),'previewPath':str(p300/'preview.jpg'),'scanRoot':str(p300),'sizeBytes':float(sz),'fileCount':n,'report':report('safe',0,[info('仅在播放内核中解码媒体','图片、GIF 与视频不会被当作程序执行；声音输出已关闭。')],n,sz)})
# Real safe video with gif preview (not used for rotation in E2E)
p281 = steam / '2811910042'
if p281.exists():
    n, sz = stat_dir(p281)
    items.append({'key':'steam:2811910042','title':'【无尽旅途】 Infinite Journeys','kind':'video','source':'steam','workshopId':'2811910042','targetPath':str(p281),'previewPath':str(p281/'preview.gif'),'scanRoot':str(p281),'sizeBytes':float(sz),'fileCount':n,'report':report('safe',0,[info('仅在播放内核中解码媒体','图片、GIF 与视频不会被当作程序执行；声音输出已关闭。')],n,sz)})
# Generated image
items.append({'key':'local:aurora','title':'极光山谷','kind':'image','source':'local','workshopId':'','targetPath':str(aurora_path),'previewPath':str(aurora_path),'scanRoot':str(aurora_path),'sizeBytes':float(aurora_path.stat().st_size),'fileCount':1,'report':report('safe',0,[info('仅在播放内核中解码媒体','图片、GIF 与视频不会被当作程序执行；声音输出已关闭。')],1,aurora_path.stat().st_size)})
# Generated GIF
items.append({'key':'local:forest','title':'流萤森林','kind':'gif','source':'local','workshopId':'','targetPath':str(gif_path),'previewPath':str(gif_path),'scanRoot':str(gif_path),'sizeBytes':float(gif_path.stat().st_size),'fileCount':1,'report':report('safe',0,[info('仅在播放内核中解码媒体','图片、GIF 与视频不会被当作程序执行；声音输出已关闭。')],1,gif_path.stat().st_size)})
# Generated web
n, sz = stat_dir(webdir)
items.append({'key':'local:tide','title':'潮汐流体','kind':'web','source':'local','workshopId':'','targetPath':str(webdir),'previewPath':tide_prev,'scanRoot':str(webdir),'sizeBytes':float(sz),'fileCount':n,'report':report('caution',25,[warn('网页壁纸运行时可能访问网络','播放内核的 WebView2 容器未限制出站网络请求；仅对可信来源启用。'),info('网页在 WebView2 沙箱中运行','未暴露本机文件或命令接口，音频输出已关闭。')],n,sz)})
# Blocked fake app
n, sz = stat_dir(fixtures)
items.append({'key':'local:blocked-app','title':'未知程序（演示已阻止）','kind':'application','source':'local','workshopId':'','targetPath':str(fixtures),'previewPath':app_prev,'scanRoot':str(fixtures),'sizeBytes':float(sz),'fileCount':n,'report':report('blocked',210,[danger('可执行程序壁纸','该壁纸的主体是 .exe 程序。LumaWall 不会启动它，也不能把它当作桌面壁纸播放。'),danger('包含 Windows 可执行文件（.exe）','1 个文件：payload.exe。LumaWall 不会运行它们，并已阻止整张壁纸。','payload.exe')],n,sz,['payload.exe'])})

def write(name, obj):
    (demo / name).write_text(json.dumps(obj, ensure_ascii=False, indent=2), encoding='utf-8')
write('library.json', {'version':1,'items':items})
write('settings.json', {'intervalMinutes':30,'autoRotate':True,'shuffle':True,'pauseOnFullscreen':True,'playbackEnabled':True,'activeKey':'','targetFps':30})
print('demo items', len(items))
