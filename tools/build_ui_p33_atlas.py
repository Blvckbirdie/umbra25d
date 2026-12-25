#!/usr/bin/env python3
"""Packages Prompt 3.3 hand-painted gothic depth/animation assets into
assets/ui/ui_p33_atlas.png (1024x1024) + assets/ui/ui_p33_atlas.json.

Does NOT touch assets/ui/ui_atlas.png (Prompt 3.1 approved menus intact)
nor assets/ui/ui_p32_atlas.png (Prompt 3.2 base intact).

Regions:
  - portrait_morgana, portrait_calenor, portrait_borin (dedicated 5-hero roster)
  - threshold_arch_painted (hand-painted gothic arch with hollow transparent doorway)
  - portrait_ring_hollow (forged iron + aged gold ring with hollow transparent center)
  - aura_flame_strip (neutral bright billowing flame for tinting to hero aura)
  - slash_ribbon_arc (neutral bright crescent weapon slash ribbon for tinting)
  - ground_shadow (soft elliptical hand-inked floor shadow)
  - buff_atk, buff_def, buff_spd (painted gothic buff emblem icons)
  - threat_arrow (crimson off-screen enemy warning chevron)
  - white (16x16 swatch)
"""
from __future__ import annotations

import collections
import json
import math
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

ART_DIR = Path(
    "/home/antigravity/.gemini/jetski/brain/v1/default/"
    "jetski_remote_agents_3p_devbox/d1b0512b-af5b-47b0-b5cc-ad5452b2488e"
)
OUT_DIR = Path("assets/ui")
OUT_DIR.mkdir(parents=True, exist_ok=True)


def remove_black_bg_floodfill(
    img: Image.Image,
    thresh: int = 6,
    seed_points: list[tuple[int, int]] | None = None,
) -> Image.Image:
    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    visited = bytearray(w * h)
    q: collections.deque[tuple[int, int]] = collections.deque()

    def is_bg(r: int, g: int, b: int) -> bool:
        return r <= thresh and g <= thresh and b <= thresh

    def try_seed(sx: int, sy: int) -> None:
        if 0 <= sx < w and 0 <= sy < h:
            r, g, b, _ = px[sx, sy]
            if is_bg(r, g, b):
                idx = sy * w + sx
                if not visited[idx]:
                    visited[idx] = 1
                    q.append((sx, sy))

    for x in range(w):
        try_seed(x, 0)
        try_seed(x, h - 1)
    for y in range(h):
        try_seed(0, y)
        try_seed(w - 1, y)
    if seed_points:
        for sx, sy in seed_points:
            try_seed(sx, sy)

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

    # Gentle 1px edge feathering against dark ink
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
                if lum < 36:
                    apx[x, y] = int(apx[x, y] * min(1.0, lum / 36.0))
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


def circular_portrait_from_cell(cell_rgb: Image.Image, size: int = 180) -> Image.Image:
    w, h = cell_rgb.size
    # Trim vertical margins so the bust fills the circular frame richly
    rgba = remove_black_bg_floodfill(cell_rgb, thresh=6)
    bbox = rgba.getbbox()
    if bbox:
        rgba = rgba.crop(bbox)
    cw, ch = rgba.size
    # Keep upper/center bust as square crop centered horizontally
    side = min(cw, ch)
    cx = cw // 2
    cy = int(ch * 0.44)
    x0 = max(0, min(cw - side, cx - side // 2))
    y0 = max(0, min(ch - side, cy - side // 2))
    sq = rgba.crop((x0, y0, x0 + side, y0 + side)).resize((size, size), Image.Resampling.LANCZOS)

    bg = Image.new("RGBA", (size, size), (16, 12, 22, 255))
    bg.paste(sq, (0, 0), sq)
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).ellipse([2, 2, size - 3, size - 3], fill=255)
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.paste(bg, (0, 0), mask)
    return out


def make_aura_flame_strip(w: int, h: int) -> Image.Image:
    """Neutral ivory-white billowing flame tongues (tintable to any hero aura color)."""
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for y in range(h):
        ny = 1.0 - (y / max(1, h - 1))  # 0 at base, 1 at tips
        for x in range(w):
            nx = (x / max(1, w - 1)) * 2.0 - 1.0  # -1..1
            # Multi-tongue sinusoidal flame silhouette
            swirl = (
                0.22 * math.sin(ny * 7.5 + nx * 2.5)
                + 0.14 * math.sin(ny * 13.0 - nx * 4.0)
                + 0.08 * math.cos(ny * 19.0 + nx * 7.0)
            )
            env = (1.0 - ny) ** 0.72
            width = max(0.05, 0.78 * env + 0.18 * math.sin(ny * math.pi))
            dist = abs(nx + swirl * 0.55) / width
            # Side tongues
            t2 = abs(nx - 0.42 * env + 0.14 * math.sin(ny * 10.0)) / max(0.05, 0.34 * (1.0 - ny * 0.85))
            t3 = abs(nx + 0.44 * env - 0.13 * math.cos(ny * 9.0)) / max(0.05, 0.32 * (1.0 - ny * 0.88))
            d = min(dist, t2 * 1.15, t3 * 1.15)
            if d < 1.0:
                core = max(0.0, 1.0 - d)
                intensity = (core ** 1.25) * (0.25 + 0.75 * (1.0 - ny * 0.68))
                # Soft painterly alpha + crisp bright core
                alpha = int(max(0, min(255, intensity * 240.0)))
                val = int(max(180, min(255, 200 + 55 * core)))
                px[x, y] = (val, val, val, alpha)
    return img.filter(ImageFilter.GaussianBlur(radius=1.1))


def make_slash_ribbon_arc(w: int, h: int) -> Image.Image:
    """Sweeping hand-inked crescent weapon slash ribbon (neutral bright ivory for tinting)."""
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    cx, cy = w * 0.30, h * 0.52
    rx, ry = w * 0.62, h * 0.42
    for y in range(h):
        for x in range(w):
            dx = (x - cx) / rx
            dy = (y - cy) / ry
            r = math.sqrt(dx * dx + dy * dy)
            ang = math.atan2(dy, dx)  # -pi..pi
            # Sweep on right half (-1.15 rad .. +1.15 rad)
            if -1.35 <= ang <= 1.35 and 0.64 <= r <= 1.04:
                t_ang = 1.0 - abs(ang) / 1.35
                thickness = 0.08 + 0.24 * (t_ang ** 0.75)
                center_r = 0.90
                d = abs(r - center_r) / max(0.02, thickness * 0.5)
                if d < 1.0:
                    streak = 0.72 + 0.28 * math.sin(r * 55.0 + ang * 6.0)
                    a = int(max(0, min(255, (1.0 - d ** 1.6) * (t_ang ** 0.55) * streak * 255.0)))
                    v = int(max(190, min(255, 210 + 45 * (1.0 - d))))
                    px[x, y] = (v, v, v, a)
    return img.filter(ImageFilter.GaussianBlur(radius=0.8))


def make_ground_shadow(w: int, h: int) -> Image.Image:
    """Soft hand-inked elliptical floor shadow stain."""
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    cx, cy = w * 0.5, h * 0.5
    rx, ry = w * 0.46, h * 0.40
    for y in range(h):
        for x in range(w):
            dx = (x - cx) / rx
            dy = (y - cy) / ry
            d = math.sqrt(dx * dx + dy * dy)
            if d < 1.0:
                a = int(max(0, min(255, ((1.0 - d * d) ** 1.4) * 205.0)))
                px[x, y] = (4, 3, 8, a)
    return img.filter(ImageFilter.GaussianBlur(radius=1.5))


def make_buff_icon(kind: str, size: int = 96) -> Image.Image:
    """Painted gothic buff emblem (attack / defense / speed) inside ornate diamond badge."""
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    c = size // 2
    r = size // 2 - 6
    if kind == "atk":
        bg = (96, 18, 22, 235)
        rim = (228, 168, 72, 255)
        sym = (255, 224, 180, 255)
    elif kind == "def":
        bg = (20, 44, 78, 235)
        rim = (196, 178, 118, 255)
        sym = (210, 234, 255, 255)
    else:
        bg = (22, 72, 46, 235)
        rim = (196, 214, 118, 255)
        sym = (212, 255, 224, 255)
    pts = [(c, c - r), (c + r, c), (c, c + r), (c - r, c)]
    d.polygon(pts, fill=bg, outline=rim, width=4)
    inner = [(c, c - r + 7), (c + r - 7, c), (c, c + r - 7), (c - r + 7, c)]
    d.polygon(inner, outline=(24, 18, 16, 180), width=2)
    if kind == "atk":
        # Crossed blade emblem
        d.line([(c - 18, c + 18), (c + 18, c - 18)], fill=sym, width=6)
        d.line([(c - 10, c + 4), (c + 4, c - 10)], fill=rim, width=4)
        d.polygon([(c + 21, c - 21), (c + 10, c - 16), (c + 16, c - 10)], fill=sym)
    elif kind == "def":
        # Gothic kite shield emblem
        sh = [(c - 16, c - 16), (c + 16, c - 16), (c + 14, c + 4), (c, c + 21), (c - 14, c + 4)]
        d.polygon(sh, fill=rim, outline=sym, width=2)
        d.line([(c, c - 13), (c, c + 16)], fill=bg, width=3)
    else:
        # Winged swift chevron
        d.polygon([(c - 18, c + 10), (c, c - 16), (c + 18, c + 10), (c, c + 1)], fill=sym)
        d.polygon([(c - 13, c + 19), (c, c + 2), (c + 13, c + 19), (c, c + 13)], fill=rim)
    return img


def make_threat_arrow(w: int, h: int) -> Image.Image:
    """Crimson pulsing off-screen enemy warning chevron with dark ink edge."""
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    pts = [
        (int(w * 0.14), int(h * 0.14)),
        (int(w * 0.88), int(h * 0.50)),
        (int(w * 0.14), int(h * 0.86)),
        (int(w * 0.34), int(h * 0.50)),
    ]
    d.polygon(pts, fill=(232, 34, 46, 255), outline=(24, 6, 10, 255), width=4)
    inner = [
        (int(w * 0.28), int(h * 0.29)),
        (int(w * 0.72), int(h * 0.50)),
        (int(w * 0.28), int(h * 0.71)),
        (int(w * 0.42), int(h * 0.50)),
    ]
    d.polygon(inner, fill=(255, 138, 128, 220))
    return img


def main() -> None:
    portraits_src = next(ART_DIR.glob("p33_portraits_mcb_*.jpg"))
    arch_ring_src = next(ART_DIR.glob("p33_arch_and_ring_*.jpg"))

    atlas_w, atlas_h = 1024, 1024
    atlas = Image.new("RGBA", (atlas_w, atlas_h), (0, 0, 0, 0))
    regions: dict[str, dict[str, int]] = {}

    def place(name: str, x: int, y: int, img: Image.Image) -> None:
        w, h = img.size
        atlas.paste(img, (x, y), img)
        regions[name] = {"x": x, "y": y, "w": w, "h": h}

    # 1. Three new dedicated circular portraits (Morgana NO HAT, Calenor, Borin)
    p_img = Image.open(portraits_src).convert("RGB")
    pw, ph = p_img.size
    cell_w = pw // 3
    y_top, y_bot = int(ph * 0.22), int(ph * 0.78)
    morgana_cell = p_img.crop((0, y_top, cell_w, y_bot))
    calenor_cell = p_img.crop((cell_w, y_top, cell_w * 2, y_bot))
    borin_cell = p_img.crop((cell_w * 2, y_top, pw, y_bot))
    place("portrait_morgana", 8, 8, circular_portrait_from_cell(morgana_cell, 180))
    place("portrait_calenor", 196, 8, circular_portrait_from_cell(calenor_cell, 180))
    place("portrait_borin", 384, 8, circular_portrait_from_cell(borin_cell, 180))

    # 2. Archway threshold (left half) + Hollow circular portrait ring (right half)
    ar_img = Image.open(arch_ring_src).convert("RGB")
    aw, ah = ar_img.size
    arch_crop = ar_img.crop((0, 0, aw // 2, ah))
    arch_rgba = remove_black_bg_floodfill(
        arch_crop,
        thresh=10,
        seed_points=[(arch_crop.width // 2, int(arch_crop.height * 0.62))],
    )
    place("threshold_arch_painted", 8, 204, trim_and_fit(arch_rgba, 380, 480, pad=2))

    ring_crop = ar_img.crop((aw // 2, 0, aw, ah))
    ring_rgba = remove_black_bg_floodfill(
        ring_crop,
        thresh=10,
        seed_points=[(ring_crop.width // 2, ring_crop.height // 2)],
    )
    ring_fit = trim_and_fit(ring_rgba, 260, 260, pad=2)
    # Guarantee center circular aperture is cleanly transparent (alpha = 0)
    rpx = ring_fit.load()
    rcx, rcy = 130.0, 130.0
    for y in range(260):
        for x in range(260):
            if math.hypot(x - rcx, y - rcy) < 68.0:
                rpx[x, y] = (0, 0, 0, 0)
    place("portrait_ring_hollow", 408, 204, ring_fit)

    # 3. Animated FX strips (tintable ivory/white)
    place("aura_flame_strip", 696, 204, make_aura_flame_strip(160, 280))
    place("slash_ribbon_arc", 696, 500, make_slash_ribbon_arc(280, 220))
    place("ground_shadow", 8, 704, make_ground_shadow(280, 76))

    # 4. Painted buff icons + pulsing crimson threat arrow
    place("buff_atk", 596, 8, make_buff_icon("atk", 96))
    place("buff_def", 700, 8, make_buff_icon("def", 96))
    place("buff_spd", 804, 8, make_buff_icon("spd", 96))
    place("threat_arrow", 408, 500, make_threat_arrow(128, 128))
    place("white", 920, 8, Image.new("RGBA", (16, 16), (255, 255, 255, 255)))

    atlas.save(OUT_DIR / "ui_p33_atlas.png", optimize=True)
    meta = {
        "schema_version": 1,
        "atlas_width": atlas_w,
        "atlas_height": atlas_h,
        "style": "gothic_p33_depth_animation_v1",
        "baked_text": False,
        "regions": regions,
    }
    (OUT_DIR / "ui_p33_atlas.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    print(f"Saved {OUT_DIR / 'ui_p33_atlas.png'} ({atlas_w}x{atlas_h}) with {len(regions)} regions")


if __name__ == "__main__":
    main()
