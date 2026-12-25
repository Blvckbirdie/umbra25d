#!/usr/bin/env python3
"""Packages Prompt 3.2 hand-painted gothic assets into assets/ui/ui_p32_atlas.png (1024x1024)
+ assets/ui/ui_p32_atlas.json without touching assets/ui/ui_atlas.png (approved menus intact).

Regions:
  - joy_base, joy_knob, go_arrow
  - hero_alaric, hero_roderick, portrait_alaric, portrait_roderick
  - equip_helmet, equip_chest, equip_boots, equip_ring, equip_necklace, equip_weapon
  - bar_blood_realistic
"""
from __future__ import annotations

import collections
import json
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

ART_DIR = Path(
    "/home/antigravity/.gemini/jetski/brain/v1/default/"
    "jetski_remote_agents_3p_devbox/d1b0512b-af5b-47b0-b5cc-ad5452b2488e"
)
OUT_DIR = Path("assets/ui")
OUT_DIR.mkdir(parents=True, exist_ok=True)


def remove_black_bg_floodfill(img: Image.Image, thresh: int = 12) -> Image.Image:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    visited = bytearray(w * h)
    q = collections.deque()

    def is_bg(r: int, g: int, b: int) -> bool:
        return r <= thresh and g <= thresh and b <= thresh

    for x in range(w):
        for y in (0, h - 1):
            r, g, b, _ = px[x, y]
            if is_bg(r, g, b):
                idx = y * w + x
                if not visited[idx]:
                    visited[idx] = 1
                    q.append((x, y))
    for y in range(h):
        for x in (0, w - 1):
            r, g, b, _ = px[x, y]
            if is_bg(r, g, b):
                idx = y * w + x
                if not visited[idx]:
                    visited[idx] = 1
                    q.append((x, y))

    while q:
        x, y = q.popleft()
        px[x, y] = (0, 0, 0, 0)
        for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= nx < w and 0 <= ny < h:
                idx = ny * w + nx
                if not visited[idx]:
                    r, g, b, _ = px[nx, ny]
                    if is_bg(r, g, b):
                        visited[idx] = 1
                        q.append((nx, ny))

    # Gentle feather on 1px silhouette edge against dark ink
    alpha = rgba.split()[3]
    eroded = alpha.filter(ImageFilter.MinFilter(3))
    r_ch, g_ch, b_ch, a_ch = rgba.split()
    epx = eroded.load()
    apx = a_ch.load()
    rpx, gpx, bpx = r_ch.load(), g_ch.load(), b_ch.load()
    for y in range(h):
        for x in range(w):
            if apx[x, y] > 0 and epx[x, y] == 0:
                lum = max(rpx[x, y], gpx[x, y], bpx[x, y])
                if lum < 40:
                    apx[x, y] = int(apx[x, y] * min(1.0, lum / 40.0))
    return Image.merge("RGBA", (r_ch, g_ch, b_ch, a_ch))


def trim_and_fit(img: Image.Image, target_w: int, target_h: int, pad: int = 2) -> Image.Image:
    bbox = img.getbbox()
    cropped = img.crop(bbox) if bbox else img
    aw = max(1, target_w - pad * 2)
    ah = max(1, target_h - pad * 2)
    cw, ch = cropped.size
    scale = min(aw / cw, ah / ch)
    nw = max(1, int(round(cw * scale)))
    nh = max(1, int(round(ch * scale)))
    resized = cropped.resize((nw, nh), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 0))
    canvas.paste(resized, ((target_w - nw) // 2, (target_h - nh) // 2), resized)
    return canvas


def circular_portrait(hero_rgba: Image.Image, crop_box: tuple[float, float, float, float], size: int = 160) -> Image.Image:
    w, h = hero_rgba.size
    face = hero_rgba.crop((int(w * crop_box[0]), int(h * crop_box[1]), int(w * crop_box[2]), int(h * crop_box[3])))
    face = face.resize((size, size), Image.Resampling.LANCZOS)
    bg = Image.new("RGBA", (size, size), (22, 16, 28, 255))
    bg.paste(face, (0, 0), face)
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).ellipse([2, 2, size - 3, size - 3], fill=255)
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.paste(bg, (0, 0), mask)
    return out


def make_realistic_blood_bar(w: int, h: int) -> Image.Image:
    """Rich painterly crimson blood-volume bar fill with organic liquid texture & specular rim."""
    img = Image.new("RGBA", (w, h), (120, 12, 18, 255))
    draw = ImageDraw.Draw(img)
    seed = 0xB100D5
    def rnd() -> float:
        nonlocal seed
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        return seed / 4294967296.0

    for y in range(h):
        t = y / max(1, h - 1)
        # Deep volumetric meniscus: bright sheen near top, rich ruby mid, dark clot belly
        if t < 0.22:
            r_base, g_base, b_base = 228, 58, 62
        elif t < 0.55:
            u = (t - 0.22) / 0.33
            r_base = int(196 - 48 * u)
            g_base = int(26 - 10 * u)
            b_base = int(32 - 12 * u)
        else:
            u = (t - 0.55) / 0.45
            r_base = int(148 - 72 * u)
            g_base = int(16 - 9 * u)
            b_base = int(20 - 10 * u)
        for x in range(0, w, 3):
            n = (rnd() - 0.5) * 24.0
            wave = 10.0 if ((x // 18 + y // 3) % 5 == 0) else 0.0
            r = max(45, min(255, int(r_base + n + wave)))
            g = max(4, min(140, int(g_base + n * 0.25)))
            b = max(6, min(140, int(b_base + n * 0.25)))
            draw.line([(x, y), (min(w - 1, x + 2), y)], fill=(r, g, b, 255))
    # Subtle dark hand-inked crosshatching inside shadow belly
    for i in range(-h, w + h, 16):
        draw.line([(i, h), (i + h // 2, h // 2)], fill=(28, 4, 8, 70), width=1)
    # Liquid meniscus specular line
    draw.rectangle([2, 2, w - 3, max(3, h // 6)], fill=(255, 160, 150, 90))
    return img


def main() -> None:
    alaric_src = next(ART_DIR.glob("p32_hero_alaric_*.jpg"))
    roderick_src = next(ART_DIR.glob("p32_hero_roderick_*.jpg"))
    equip_src = next(ART_DIR.glob("p32_equip_icons_*.jpg"))
    ctrl_src = next(ART_DIR.glob("p32_controls_sheet_*.jpg"))

    atlas_w, atlas_h = 1024, 1024
    atlas = Image.new("RGBA", (atlas_w, atlas_h), (0, 0, 0, 0))
    regions: dict[str, dict[str, int]] = {}

    def place(name: str, x: int, y: int, img: Image.Image) -> None:
        w, h = img.size
        atlas.paste(img, (x, y), img)
        regions[name] = {"x": x, "y": y, "w": w, "h": h}

    # 1. Alaric & Roderick full-body cutouts (top-left & top-mid-left)
    alaric_rgba = remove_black_bg_floodfill(Image.open(alaric_src), thresh=6)
    roderick_rgba = remove_black_bg_floodfill(Image.open(roderick_src), thresh=6)
    place("hero_alaric", 8, 8, trim_and_fit(alaric_rgba, 340, 460, pad=2))
    place("hero_roderick", 356, 8, trim_and_fit(roderick_rgba, 340, 460, pad=2))

    # 2. Circular profile portraits cropped from the hero illustrations
    place("portrait_alaric", 708, 8, circular_portrait(alaric_rgba, (0.34, 0.10, 0.72, 0.42), 148))
    place("portrait_roderick", 864, 8, circular_portrait(roderick_rgba, (0.30, 0.12, 0.68, 0.44), 148))

    # 3. Controls sheet (joystick base, knob, GO arrow) — exact horizontal splits
    ctrl_img = Image.open(ctrl_src).convert("RGB")
    cw, ch = ctrl_img.size
    joy_base = remove_black_bg_floodfill(ctrl_img.crop((0, 0, int(cw * 0.37), ch)), thresh=6)
    joy_knob = remove_black_bg_floodfill(ctrl_img.crop((int(cw * 0.37), 0, int(cw * 0.62), ch)), thresh=6)
    go_arrow = remove_black_bg_floodfill(ctrl_img.crop((int(cw * 0.62), 0, cw, ch)), thresh=6)
    place("joy_base", 8, 480, trim_and_fit(joy_base, 236, 236, pad=2))
    place("joy_knob", 252, 512, trim_and_fit(joy_knob, 168, 168, pad=2))
    place("go_arrow", 432, 520, trim_and_fit(go_arrow, 260, 140, pad=2))

    # 4. Realistic painted blood bar fill
    place("bar_blood_realistic", 708, 176, make_realistic_blood_bar(300, 32))

    # 5. 6 Equipment icons (3x2 grid)
    eq_img = Image.open(equip_src).convert("RGB")
    ew, eh = eq_img.size
    cell_w = ew // 3
    cell_h = eh // 2
    eq_names = [
        ("equip_helmet", 0, 0),
        ("equip_chest", 1, 0),
        ("equip_boots", 2, 0),
        ("equip_ring", 0, 1),
        ("equip_necklace", 1, 1),
        ("equip_weapon", 2, 1),
    ]
    for idx, (ename, col, row) in enumerate(eq_names):
        cell = eq_img.crop((col * cell_w, row * cell_h, (col + 1) * cell_w, (row + 1) * cell_h))
        cell_rgba = remove_black_bg_floodfill(cell, thresh=6)
        gx = 8 + (idx % 6) * 164
        gy = 740
        place(ename, gx, gy, trim_and_fit(cell_rgba, 152, 152, pad=2))

    # 6. White swatch & painted gold/iron ring
    place("white", 708, 224, Image.new("RGBA", (16, 16), (255, 255, 255, 255)))

    atlas.save(OUT_DIR / "ui_p32_atlas.png", optimize=True)
    meta = {
        "schema_version": 1,
        "atlas_width": atlas_w,
        "atlas_height": atlas_h,
        "style": "gothic_p32_hud_and_meta_v1",
        "baked_text": False,
        "regions": regions,
    }
    (OUT_DIR / "ui_p32_atlas.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    print(f"Saved {OUT_DIR / 'ui_p32_atlas.png'} ({atlas_w}x{atlas_h}) with {len(regions)} regions")


if __name__ == "__main__":
    main()
