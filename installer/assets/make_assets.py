# Genera el logo de GetAKick (icono .ico/.png e imagenes del instalador). Uso: python3 make_assets.py
import math
from PIL import Image, ImageDraw, ImageFilter, ImageFont
B = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
def grad(w, h, c1, c2):
    im = Image.new("RGB", (w, h)); px = im.load()
    for y in range(h):
        t = y / max(1, h - 1)
        for x in range(w): px[x, y] = tuple(int(c1[i] + (c2[i] - c1[i]) * t) for i in range(3))
    return im
def kick_curve(w, h, x0, x1, ymid, amp, S):
    pts = []; n = 600
    for i in range(n + 1):
        t = i / n; x = x0 + (x1 - x0) * t
        ph = 2 * math.pi * (3.2 * t + 7.5 * (1 - math.exp(-5 * t)) / 5)   # frecuencia que cae = pitch envelope de un kick
        a = amp * math.exp(-2.6 * t) * (1 if t > 0.012 else t / 0.012)
        pts.append((x, ymid - a * math.sin(ph)))
    return pts
def wave_layer(size, pts, widths, cols):
    out = Image.new("RGBA", size, (0, 0, 0, 0))
    for wd, col, blur in zip(widths, cols, (14, 6, 0)):
        l = Image.new("RGBA", size, (0, 0, 0, 0)); ImageDraw.Draw(l).line(pts, fill=col, width=wd, joint="curve")
        if blur: l = l.filter(ImageFilter.GaussianBlur(blur))
        out = Image.alpha_composite(out, l)
    return out
def icon(px):
    S = 4; n = px * S; r = int(n * 0.22)
    bg = grad(n, n, (46, 24, 92), (14, 10, 34)).convert("RGBA")
    mask = Image.new("L", (n, n), 0); ImageDraw.Draw(mask).rounded_rectangle((0, 0, n - 1, n - 1), r, fill=255)
    pts = kick_curve(n, n, n * 0.10, n * 0.90, n * 0.46, n * 0.30, S)
    bg = Image.alpha_composite(bg, wave_layer((n, n), pts, (int(n * .06), int(n * .035), int(n * .018)), ((140, 90, 255, 150), (150, 110, 255, 255), (235, 225, 255, 255))))
    d = ImageDraw.Draw(bg); f = ImageFont.truetype(B, int(n * 0.145)); t = "GETAKICK"
    wtxt = d.textlength(t, font=f); d.text(((n - wtxt) / 2, n * 0.76), t, font=f, fill=(225, 215, 255, 255))
    out = Image.new("RGBA", (n, n), (0, 0, 0, 0)); out.paste(bg, (0, 0), mask)
    return out.resize((px, px), Image.LANCZOS)
big = icon(512); big.save("logo.png")
icon(256).save("GetAKick.ico", sizes=[(256, 256), (128, 128), (64, 64), (48, 48), (32, 32), (16, 16)])
# imagen grande del asistente (164x314)
W, H, S = 164, 314, 3; w, h = W * S, H * S
im = grad(w, h, (52, 26, 104), (10, 8, 26)).convert("RGBA")
pts = kick_curve(w, h, w * 0.04, w * 0.96, h * 0.42, w * 0.34, S)
im = Image.alpha_composite(im, wave_layer((w, h), pts, (int(w * .07), int(w * .04), int(w * .02)), ((140, 90, 255, 140), (150, 110, 255, 255), (235, 225, 255, 255))))
d = ImageDraw.Draw(im)
f1 = ImageFont.truetype(B, int(w * 0.15)); f2 = ImageFont.truetype(B, int(w * 0.058))
for txt, f, y, col in (("GETAKICK", f1, h * 0.64, (240, 232, 255)), ("HARDSTYLE KICK SYNTH", f2, h * 0.73, (170, 140, 255)), ("by llisomusic", f2, h * 0.93, (200, 190, 235))):
    d.text(((w - d.textlength(txt, font=f)) / 2, y), txt, font=f, fill=col + (255,))
im.convert("RGB").resize((W, H), Image.LANCZOS).save("wizard.bmp")
icon(220).resize((55, 55), Image.LANCZOS).convert("RGB").save("wizard_small.bmp") if False else None
sm = icon(220).resize((55, 55), Image.LANCZOS); bgc = Image.new("RGB", (55, 55), (255, 255, 255)); bgc.paste(sm, (0, 0), sm); bgc.save("wizard_small.bmp")
