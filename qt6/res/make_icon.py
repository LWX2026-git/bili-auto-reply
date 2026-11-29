# -*- coding: utf-8 -*-
"""生成 Q 版鲸鱼娘图标：多尺寸 PNG + ICO"""
from PIL import Image, ImageDraw
import math, os

S = 1024  # 先在 1024 上画，再缩，边缘才干净

def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))

def rounded_bg(size, radius_ratio=0.22):
    """深海底色 + 从中心向外的径向渐变"""
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # 底色
    top = (18, 32, 52)
    bottom = (10, 18, 30)
    for y in range(size):
        d.line([(0, y), (size, y)], fill=lerp(top, bottom, y / size))
    # 圆形径向高光，让画面有纵深
    glow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    cx, cy = size * 0.5, size * 0.38
    for r in range(int(size * 0.62), 0, -4):
        t = 1 - r / (size * 0.62)
        a = int(26 * (t ** 1.8))
        gd.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(76, 201, 240, a))
    img = Image.alpha_composite(img, glow)
    # 圆角裁切
    mask = Image.new("L", (size, size), 0)
    md = ImageDraw.Draw(mask)
    r = int(size * radius_ratio)
    md.rounded_rectangle([0, 0, size - 1, size - 1], radius=r, fill=255)
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.paste(img, (0, 0), mask)
    return out

def draw_whale_girl(img):
    """Q 版鲸鱼娘头像：蓝发 + 鳍耳 + 呆毛 + 鲸尾"""
    d = ImageDraw.Draw(img, "RGBA")
    cx = S * 0.5

    # ---- 身后的鲸尾（先画，压在头发下面）----
    tail_pts = [
        (cx + 0.02*S, 0.72*S),
        (cx + 0.20*S, 0.80*S),
        (cx + 0.34*S, 0.72*S),
        (cx + 0.40*S, 0.60*S),
        (cx + 0.30*S, 0.62*S),
        (cx + 0.26*S, 0.70*S),
        (cx + 0.16*S, 0.74*S),
        (cx + 0.02*S, 0.68*S),
    ]
    d.polygon(tail_pts, fill=(43, 159, 212, 235))
    # 尾鳍高光
    d.polygon([(cx+0.28*S,0.63*S),(cx+0.37*S,0.61*S),(cx+0.33*S,0.70*S)],
              fill=(76, 201, 240, 200))

    # ---- 头发外层（深蓝）----
    hair_out = [
        (cx - 0.34*S, 0.46*S),
        (cx - 0.36*S, 0.30*S),
        (cx - 0.28*S, 0.18*S),
        (cx - 0.10*S, 0.12*S),
        (cx + 0.10*S, 0.12*S),
        (cx + 0.28*S, 0.18*S),
        (cx + 0.36*S, 0.30*S),
        (cx + 0.34*S, 0.46*S),
        (cx + 0.30*S, 0.62*S),
        (cx + 0.18*S, 0.70*S),
        (cx - 0.18*S, 0.70*S),
        (cx - 0.30*S, 0.62*S),
    ]
    d.polygon(hair_out, fill=(28, 74, 122, 255))

    # ---- 脸 ----
    d.ellipse([cx - 0.235*S, 0.26*S, cx + 0.235*S, 0.66*S], fill=(255, 236, 224, 255))

    # ---- 刘海（盖在脸上方）----
    bangs = [
        (cx - 0.30*S, 0.34*S),
        (cx - 0.28*S, 0.22*S),
        (cx - 0.10*S, 0.16*S),
        (cx + 0.10*S, 0.16*S),
        (cx + 0.28*S, 0.22*S),
        (cx + 0.30*S, 0.34*S),
        (cx + 0.20*S, 0.30*S),
        (cx + 0.14*S, 0.38*S),
        (cx + 0.06*S, 0.29*S),
        (cx - 0.02*S, 0.38*S),
        (cx - 0.10*S, 0.29*S),
        (cx - 0.18*S, 0.37*S),
    ]
    d.polygon(bangs, fill=(41, 106, 166, 255))

    # ---- 呆毛 ----
    d.polygon([(cx-0.03*S,0.16*S),(cx+0.02*S,0.10*S),(cx+0.06*S,0.15*S)],
              fill=(76, 201, 240, 255))
    d.line([(cx+0.005*S,0.155*S),(cx+0.045*S,0.075*S)], fill=(76,201,240,255), width=int(0.012*S))

    # ---- 鳍耳（两侧）----
    # 左
    d.polygon([(cx-0.30*S,0.36*S),(cx-0.44*S,0.32*S),(cx-0.40*S,0.44*S),(cx-0.30*S,0.46*S)],
              fill=(76, 201, 240, 240))
    # 右
    d.polygon([(cx+0.30*S,0.36*S),(cx+0.44*S,0.32*S),(cx+0.40*S,0.44*S),(cx+0.30*S,0.46*S)],
              fill=(76, 201, 240, 240))

    # ---- 眼睛（深海蓝，带高光）----
    for sx in (-1, 1):
        ex = cx + sx * 0.105*S
        ey = 0.44*S
        d.ellipse([ex-0.062*S, ey-0.070*S, ex+0.062*S, ey+0.070*S], fill=(255,255,255,255))
        d.ellipse([ex-0.048*S, ey-0.056*S, ex+0.048*S, ey+0.058*S], fill=(30, 92, 150, 255))
        d.ellipse([ex-0.028*S, ey-0.032*S, ex+0.028*S, ey+0.034*S], fill=(12, 42, 78, 255))
        # 高光
        d.ellipse([ex-0.022*S, ey-0.042*S, ex+0.004*S, ey-0.014*S], fill=(255,255,255,235))
        d.ellipse([ex+0.012*S, ey+0.014*S, ex+0.028*S, ey+0.030*S], fill=(180, 230, 255, 190))

    # ---- 腮红 ----
    d.ellipse([cx-0.195*S, 0.50*S, cx-0.115*S, 0.545*S], fill=(255, 150, 160, 90))
    d.ellipse([cx+0.115*S, 0.50*S, cx+0.195*S, 0.545*S], fill=(255, 150, 160, 90))

    # ---- 嘴（小）----
    d.arc([cx-0.030*S, 0.525*S, cx+0.030*S, 0.565*S], 20, 160, fill=(198, 96, 104, 255), width=int(0.010*S))

    # ---- 领口（女仆风白边）----
    d.polygon([(cx-0.16*S,0.66*S),(cx-0.10*S,0.72*S),(cx+0.10*S,0.72*S),(cx+0.16*S,0.66*S),
               (cx+0.13*S,0.80*S),(cx-0.13*S,0.80*S)], fill=(236, 245, 252, 255))
    # 小鲸鱼刺绣（一个简单的小鲸鱼轮廓）
    d.ellipse([cx-0.045*S, 0.735*S, cx+0.030*S, 0.775*S], fill=(43, 159, 212, 255))
    d.polygon([(cx+0.020*S,0.740*S),(cx+0.052*S,0.728*S),(cx+0.046*S,0.760*S)],
              fill=(43, 159, 212, 255))
    return img

def main():
    base = rounded_bg(S)
    base = draw_whale_girl(base)
    outdir = os.path.dirname(os.path.abspath(__file__))
    # 主图
    base.save(os.path.join(outdir, "icon.png"))
    # 多尺寸 ICO（Windows 会用最合适的那个）
    sizes = [256, 128, 64, 48, 32, 24, 16]
    imgs = [base.resize((s, s), Image.LANCZOS) for s in sizes]
    imgs[0].save(os.path.join(outdir, "icon.ico"), format="ICO",
                 sizes=[(s, s) for s in sizes], append_images=imgs[1:])
    # 单独导出几个常用尺寸
    for s in (256, 64, 32):
        base.resize((s, s), Image.LANCZOS).save(os.path.join(outdir, f"icon_{s}.png"))
    print("done")

main()
