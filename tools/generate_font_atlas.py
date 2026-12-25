#!/usr/bin/env python3
"""Offline font atlas generator for Umbra25D / Blood Song.

Rasterizes a TTF/OTF font using Pillow (FreeType offline only) into an RGBA8
PNG atlas + versioned JSON metrics sidecar. Runtime never links FreeType: it
only decodes UTF-8 -> codepoint -> textured quad (same vk_sprite25d path as
Flipbook 2D).
"""

from __future__ import annotations

import argparse
import json
import math
import pathlib
import sys
from PIL import Image, ImageDraw, ImageFont

PT_BR_CODEPOINTS: list[int] = sorted(
    set(range(0x20, 0x7F))
    | {
        # pt-BR uppercase & lowercase + umlaut
        ord(c)
        for c in "ÁÀÂÃÄÇÉÊËÍÎÏÓÔÕÖÚÛÜáàâãäçéêëíîïóôõöúûü"
        # Typographic punctuation & symbols used in canon/acceptance tests
        + "«»“”‘’—–…•×÷°¡¿±"
        # Replacement glyph for invalid UTF-8 / missing codepoints
        + "\uFFFD"
    }
)


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Generate RGBA8 font atlas + JSON metrics")
    p.add_argument("--font", required=True, help="Path to TTF/OTF font file")
    p.add_argument("--id", required=True, help="Font ID (e.g. title_gothic, body_ui)")
    p.add_argument("--family", required=True, help="Display family name")
    p.add_argument("--weight", type=int, default=700, help="Weight label (e.g. 500, 700, 800)")
    p.add_argument("--license", default="OFL-1.1", help="License identifier")
    p.add_argument("--size", type=int, default=32, help="Rasterized pixel size")
    p.add_argument("--padding", type=int, default=3, help="Transparent padding around each glyph")
    p.add_argument("--atlas-width", type=int, default=512, help="Max atlas width (<=2048)")
    p.add_argument("--tabular-digits", action="store_true", help="Force equal advance for ASCII digits 0..9")
    p.add_argument("--variation-wght", type=float, default=0.0, help="Optional variable font weight axis")
    p.add_argument("--out-png", required=True, help="Output RGBA8 PNG atlas path")
    p.add_argument("--out-json", required=True, help="Output JSON metrics path")
    return p.parse_args()


def load_font(font_path: str, size: int, wght: float) -> ImageFont.FreeTypeFont:
    font = ImageFont.truetype(font_path, size=size)
    if wght > 0.0 and hasattr(font, "get_variation_axes"):
        try:
            axes = font.get_variation_axes()
            vals = []
            for ax in axes:
                name = ax.get("name", b"")
                if isinstance(name, bytes):
                    name = name.decode("ascii", errors="ignore")
                if name.lower().startswith("weight") or name.lower() == "wght":
                    vals.append(max(ax["minimum"], min(ax["maximum"], wght)))
                else:
                    vals.append(ax["default"])
            if vals:
                font.set_variation_by_axes(vals)
        except Exception:
            pass
    return font


def main() -> int:
    args = parse_args()
    if args.atlas_width <= 0 or args.atlas_width > 2048:
        print(f"ERR_INVALID_ATLAS_WIDTH: {args.atlas_width}", file=sys.stderr)
        return 1

    font = load_font(args.font, args.size, args.variation_wght)
    ascent, descent = font.getmetrics()
    line_height = ascent + descent

    # Measure every glyph first
    dummy = Image.new("RGBA", (128, 128), (0, 0, 0, 0))
    draw = ImageDraw.Draw(dummy)

    entries = []
    digit_advances = []
    for cp in PT_BR_CODEPOINTS:
        ch = chr(cp)
        bbox = draw.textbbox((0, 0), ch, font=font, anchor="ls")
        advance = float(font.getlength(ch))
        if cp in range(ord("0"), ord("9") + 1):
            digit_advances.append(advance)

        if bbox is None or (bbox[2] <= bbox[0]) or (bbox[3] <= bbox[1]):
            entries.append(
                {
                    "cp": cp,
                    "ch": ch,
                    "x0": 0,
                    "y0": 0,
                    "w": 0,
                    "h": 0,
                    "bearing_x": 0.0,
                    "bearing_y": 0.0,
                    "advance": advance,
                }
            )
        else:
            x0, y0, x1, y1 = bbox
            entries.append(
                {
                    "cp": cp,
                    "ch": ch,
                    "x0": int(math.floor(x0)),
                    "y0": int(math.floor(y0)),
                    "w": int(math.ceil(x1) - math.floor(x0)),
                    "h": int(math.ceil(y1) - math.floor(y0)),
                    "bearing_x": float(math.floor(x0)),
                    "bearing_y": float(math.floor(y0)),
                    "advance": advance,
                }
            )

    tabular_advance = max(digit_advances) if (args.tabular_digits and digit_advances) else 0.0

    # Shelf-pack into atlas width
    pad = max(1, args.padding)
    cx = pad
    cy = pad
    row_h = 0
    packed = []

    for e in entries:
        gw = e["w"]
        gh = e["h"]
        if gw > 0 and gh > 0:
            if cx + gw + pad > args.atlas_width:
                cx = pad
                cy += row_h + pad
                row_h = 0
            px = cx
            py = cy
            cx += gw + pad
            row_h = max(row_h, gh)
        else:
            px = 0
            py = 0
        packed.append((e, px, py))

    raw_h = cy + row_h + pad
    atlas_h = 1
    while atlas_h < raw_h:
        atlas_h *= 2
    if atlas_h > 2048:
        print(f"ERR_ATLAS_HEIGHT_EXCEEDED: {atlas_h} > 2048", file=sys.stderr)
        return 1

    # White RGB + alpha coverage (allows arbitrary tinting/outlines in vk_sprite25d)
    atlas = Image.new("RGBA", (args.atlas_width, atlas_h), (255, 255, 255, 0))
    adraw = ImageDraw.Draw(atlas)

    glyph_records = []
    for e, px, py in packed:
        gw = e["w"]
        gh = e["h"]
        cp = e["cp"]
        if gw > 0 and gh > 0:
            # Render character so its tight bbox lands at (px, py)
            draw_x = px - e["x0"]
            draw_y = py - e["y0"]
            adraw.text((draw_x, draw_y), e["ch"], font=font, fill=(255, 255, 255, 255), anchor="ls")

        adv = e["advance"]
        if tabular_advance > 0.0 and cp in range(ord("0"), ord("9") + 1):
            # Center digit glyph horizontally inside fixed tabular cell
            shift = (tabular_advance - adv) * 0.5
            bx = round(e["bearing_x"] + shift, 3)
            adv = tabular_advance
        else:
            bx = round(e["bearing_x"], 3)

        glyph_records.append(
            {
                "codepoint": cp,
                "x": px,
                "y": py,
                "w": gw,
                "h": gh,
                "advance": round(adv, 3),
                "bearing_x": bx,
                "bearing_y": round(e["bearing_y"], 3),
            }
        )

    out_png = pathlib.Path(args.out_png)
    out_json = pathlib.Path(args.out_json)
    out_png.parent.mkdir(parents=True, exist_ok=True)
    out_json.parent.mkdir(parents=True, exist_ok=True)

    atlas.save(out_png, format="PNG")
    meta = {
        "version": 1,
        "font_id": args.id,
        "family": args.family,
        "weight": args.weight,
        "license": args.license,
        "atlas_file": out_png.name,
        "atlas_width": args.atlas_width,
        "atlas_height": atlas_h,
        "pixel_size": args.size,
        "line_height": float(line_height),
        "ascent": float(ascent),
        "descent": float(descent),
        "tabular_digits": bool(args.tabular_digits),
        "glyphs": glyph_records,
    }
    out_json.write_text(json.dumps(meta, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Generated {out_png} ({args.atlas_width}x{atlas_h}) + {out_json} ({len(glyph_records)} glyphs)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
