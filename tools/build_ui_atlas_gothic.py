#!/usr/bin/env python3
"""Packages hand-painted gothic UI elements into assets/ui/ui_atlas.png (1024x1024)
+ assets/ui/ui_atlas.json and exports assets/ui/menu_bg_gothic.png (1280x720 RGBA8).

Uses edge flood-fill background removal (so dark ink interiors stay 100% opaque).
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


def remove_black_bg_floodfill(img: Image.Image, thresh: int = 24) -> Image.Image:
    """Removes exterior near-black background via border flood-fill while preserving
    all interior dark ink lines (#0D0B12)."""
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

    # Gentle feather on immediate 1-px outer silhouette against dark ink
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
                if lum < 45:
                    apx[x, y] = int(apx[x, y] * min(1.0, lum / 45.0))
    return Image.merge("RGBA", (r_ch, g_ch, b_ch, a_ch))


def trim_and_fit(img: Image.Image, target_w: int, target_h: int, pad: int = 2) -> Image.Image:
    bbox = img.getbbox()
    cropped = img.crop(bbox) if bbox else img
    avail_w = max(1, target_w - pad * 2)
    avail_h = max(1, target_h - pad * 2)
    cw, ch = cropped.size
    scale = min(avail_w / cw, avail_h / ch)
    nw = max(1, int(round(cw * scale)))
    nh = max(1, int(round(ch * scale)))
    resized = cropped.resize((nw, nh), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 0))
    canvas.paste(resized, ((target_w - nw) // 2, (target_h - nh) // 2), resized)
    return canvas


def trim_stretch(img: Image.Image, target_w: int, target_h: int) -> Image.Image:
    bbox = img.getbbox()
    cropped = img.crop(bbox) if bbox else img
    return cropped.resize((target_w, target_h), Image.Resampling.LANCZOS)


def make_painterly_bar_fill(w: int, h: int) -> Image.Image:
    """Neutral bright ivory/silver painterly brush-textured bar fill (tinted in runtime
    to crimson HP, hero aura color, or boss crimson)."""
    img = Image.new("RGBA", (w, h), (225, 220, 214, 255))
    draw = ImageDraw.Draw(img)
    # Deterministic organic brushstroke bands and subtle grain
    seed = 0x51A7
    def rnd() -> float:
        nonlocal seed
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        return seed / 4294967296.0

    for y in range(h):
        t = y / max(1, h - 1)
        # Lighter top edge, slightly darker lower belly like painted gouache
        shade = 1.0 - 0.22 * (t ** 1.4) + (0.09 if t < 0.18 else 0.0)
        for x in range(0, w, 4):
            n = (rnd() - 0.5) * 26.0
            v = max(130, min(255, int(230 * shade + n)))
            draw.line([(x, y), (min(w - 1, x + 3), y)], fill=(v, max(125, v - 4), max(120, v - 8), 255))
    # Subtle diagonal painted hatching lines
    for i in range(-h, w + h, 14):
        draw.line([(i, h), (i + h, 0)], fill=(190, 184, 178, 55), width=1)
    # Hand-inked inner sheen streak
    draw.rectangle([2, 2, w - 3, max(3, h // 5)], fill=(252, 248, 242, 95))
    return img


def main() -> None:
    panel_src = next(ART_DIR.glob("ui_panel_gothic_*.jpg"))
    buttons_src = next(ART_DIR.glob("ui_buttons_gothic_*.jpg"))
    icons_src = next(ART_DIR.glob("ui_icons_gothic_*.jpg"))
    touch_src = next(ART_DIR.glob("ui_portrait_touch_gothic_*.jpg"))
    bg_src = next(ART_DIR.glob("menu_bg_gothic_*.jpg"))

    # Export painterly atmospheric menu backdrop (1280x720 RGBA8 <= 2048x2048)
    bg_img = Image.open(bg_src).convert("RGBA").resize((1280, 720), Image.Resampling.LANCZOS)
    bg_img.save(OUT_DIR / "menu_bg_gothic.png", optimize=True)
    print(f"Saved {OUT_DIR / 'menu_bg_gothic.png'} {bg_img.size}")

    atlas_w, atlas_h = 1024, 1024
    atlas = Image.new("RGBA", (atlas_w, atlas_h), (0, 0, 0, 0))
    regions: dict[str, dict[str, int]] = {}

    def place(name: str, x: int, y: int, img: Image.Image) -> None:
        w, h = img.size
        atlas.paste(img, (x, y), img)
        regions[name] = {"x": x, "y": y, "w": w, "h": h}

    # Solid white swatch (top-left tiny block with padding)
    white = Image.new("RGBA", (16, 16), (255, 255, 255, 255))
    place("white", 4, 4, white)

    # Painterly bar fill swatch (neutral grayscale/ivory for runtime tinting)
    bar_fill = make_painterly_bar_fill(256, 36)
    place("bar_fill", 28, 4, bar_fill)

    # 1. Gothic wrought-iron panel frame (512x512 -> 480x480)
    panel_rgba = remove_black_bg_floodfill(Image.open(panel_src), thresh=10)
    panel_tile = trim_stretch(panel_rgba, 480, 480)
    place("panel", 8, 52, panel_tile)

    # 2. Circular gothic medallion (touch button backing & portrait frame)
    touch_rgba = remove_black_bg_floodfill(Image.open(touch_src), thresh=10)
    touch_tile = trim_and_fit(touch_rgba, 224, 224, pad=2)
    place("touch_circle", 504, 52, touch_tile)

    # 3. 4 Gothic Button States (stacked vertically inside ui_buttons_gothic)
    btn_img = Image.open(buttons_src).convert("RGB")
    bw, bh = btn_img.size
    band_h = bh // 4
    state_names = ["button_normal", "button_focus", "button_pressed", "button_disabled"]
    for i, sname in enumerate(state_names):
        band = btn_img.crop((0, i * band_h, bw, (i + 1) * band_h))
        band_rgba = remove_black_bg_floodfill(band, thresh=10)
        tile = trim_and_fit(band_rgba, 480, 108, pad=2)
        place(sname, 8, 548 + i * 116, tile)

    # Alias legacy "button" region to "button_normal" for backwards compatibility
    regions["button"] = dict(regions["button_normal"])

    # 4. 8 Hand-Painted Gothic Icons (4 cols x 2 rows)
    ic_img = Image.open(icons_src).convert("RGB")
    iw, ih = ic_img.size
    cell_w = iw // 4
    cell_h = ih // 2
    icon_names = [
        ("slot1_icon", 0, 0),
        ("slot2_icon", 1, 0),
        ("slot3_icon", 2, 0),
        ("slot4_icon", 3, 0),
        ("potion_icon", 0, 1),
        ("lock_icon", 1, 1),
        ("coin_icon", 2, 1),
        ("rune_icon", 3, 1),
    ]
    portrait_emblem = None
    for idx, (iname, col, row) in enumerate(icon_names):
        cell = ic_img.crop((col * cell_w, row * cell_h, (col + 1) * cell_w, (row + 1) * cell_h))
        cell_rgba = remove_black_bg_floodfill(cell, thresh=14)
        tile = trim_and_fit(cell_rgba, 116, 116, pad=2)
        gx = 504 + (idx % 4) * 124
        gy = 304 + (idx // 4) * 128
        place(iname, gx, gy, tile)
        if iname == "slot4_icon":
            portrait_emblem = trim_and_fit(cell_rgba, 128, 128, pad=2)

    # Portrait frame reuses the painted medallion + gothic winged flame crest placeholder
    portrait_tile = trim_and_fit(touch_rgba, 224, 224, pad=2)
    if portrait_emblem is not None:
        portrait_tile.paste(portrait_emblem, (48, 48), portrait_emblem)
    place("portrait", 744, 52, portrait_tile)

    # 5. Decorative horizontal gothic bar frame (reuses cropped iron beam from button_normal)
    btn_norm_full = Image.open(buttons_src).convert("RGB").crop((0, 0, bw, band_h))
    bar_frame_rgba = remove_black_bg_floodfill(btn_norm_full, thresh=10)
    bar_frame_tile = trim_stretch(bar_frame_rgba, 480, 56)
    place("bar_frame", 504, 584, bar_frame_tile)

    atlas.save(OUT_DIR / "ui_atlas.png", optimize=True)
    meta = {
        "schema_version": 2,
        "atlas_width": atlas_w,
        "atlas_height": atlas_h,
        "style": "gothic_hand_painted_v1",
        "baked_text": False,
        "regions": regions,
    }
    (OUT_DIR / "ui_atlas.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    print(f"Saved {OUT_DIR / 'ui_atlas.png'} ({atlas_w}x{atlas_h}) with {len(regions)} regions")


if __name__ == "__main__":
    main()
