#!/usr/bin/env python3
"""Generates the AegisGuard launcher icons (hexagonal shield + padlock)."""
import math
import os

from PIL import Image, ImageDraw

SIZES = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}


def make(size):
    s = size
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, s - 1, s - 1], radius=int(s * 0.22), fill=(15, 23, 42, 255))

    cx, cy, r = s / 2, s / 2, s * 0.34
    pts = []
    for i in range(6):
        a = math.pi / 3 * i - math.pi / 6
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))

    # Vertical blue -> green gradient clipped to the shield.
    grad = Image.new("RGB", (s, s))
    gd = ImageDraw.Draw(grad)
    for y in range(s):
        t = y / max(1, s - 1)
        gd.line([(0, y), (s, y)],
                fill=(int(59 * (1 - t) + 16 * t),
                      int(130 * (1 - t) + 185 * t),
                      int(246 * (1 - t) + 129 * t)))
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).polygon(pts, fill=255)
    img.paste(grad, (0, 0), mask)

    # Padlock.
    lw, lh = int(s * 0.26), int(s * 0.20)
    lx, ly = int(cx - lw / 2), int(cy - lh / 2 + s * 0.03)
    d.rounded_rectangle([lx, ly, lx + lw, ly + lh], radius=max(2, int(s * 0.03)),
                        fill=(255, 255, 255, 255))
    aw = int(lw * 0.62)
    ax = int(cx - aw / 2)
    d.arc([ax, ly - int(s * 0.10), ax + aw, ly + int(s * 0.08)],
          180, 360, fill=(255, 255, 255, 255), width=max(2, int(s * 0.045)))
    # Keyhole.
    d.ellipse([cx - s * 0.02, cy - s * 0.005, cx + s * 0.02, cy + s * 0.035],
              fill=(15, 23, 42, 255))

    # "Blocked" slash.
    d.line([(cx - r * 0.95, cy - r * 0.95), (cx + r * 0.95, cy + r * 0.95)],
           fill=(239, 68, 68, 255), width=max(2, int(s * 0.045)))
    return img


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    for bucket, size in SIZES.items():
        out = os.path.join(root, "res", "mipmap-" + bucket, "ic_launcher.png")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        make(size).save(out)
        print("wrote", out)


if __name__ == "__main__":
    main()
