from PIL import Image, ImageDraw
from pathlib import Path

root = Path(__file__).resolve().parents[1]
assets = root / 'assets'
assets.mkdir(exist_ok=True)
S = 1024
img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
grad = Image.new('RGB', (S, S))
gp = grad.load()
c0 = (0x87, 0xF3, 0xD9); c1 = (0x5B, 0xDD, 0xBB); c2 = (0x2E, 0xB5, 0xA8)
for y in range(S):
    for x in range(S):
        t = (x + y) / (2 * S)
        if t < 0.55:
            k = t / 0.55; a, b = c0, c1
        else:
            k = (t - 0.55) / 0.45; a, b = c1, c2
        gp[x, y] = tuple(int(a[i] + (b[i] - a[i]) * k) for i in range(3))
mask = Image.new('L', (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle([4, 4, S - 5, S - 5], radius=int(S * 0.27), fill=255)
img.paste(grad, (0, 0), mask)
d = ImageDraw.Draw(img)
ink = (0x08, 0x27, 0x21, 255)
d.rounded_rectangle([S*0.23, S*0.26, S*0.77, S*0.68], radius=int(S*0.085), fill=ink)
mint = (0x7D, 0xEF, 0xD4, 255)
d.polygon([(S*0.43, S*0.35), (S*0.62, S*0.47), (S*0.43, S*0.59)], fill=mint)
d.rounded_rectangle([S*0.35, S*0.74, S*0.65, S*0.805], radius=int(S*0.03), fill=ink)
img.resize((256, 256), Image.LANCZOS).save(assets / 'app.png')
img.save(assets / 'app.ico', sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)])
print('assets written')
