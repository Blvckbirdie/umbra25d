#!/usr/bin/env python3
"""Professional sprite cutout cleanup: defringe, white-pocket unmixing,
nearest-neighbor color decontamination, alpha==0 color bleed, and Sobel 3x3
normal-map regeneration for Blood Song / Umbra 2.5D painted sprite atlases.

Zero third-party dependencies beyond Pillow (PIL).
"""

from __future__ import annotations

import argparse
from collections import deque
import json
import math
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from PIL import Image, ImageFilter

DEFAULT_ASSETS_DIR = Path("/home/antigravity/umbra25d/games/blood_song/assets")

DEFAULT_TARGETS = [
    {
        "atlas": "alaric_painted_atlas.png",
        "normal": "alaric_painted_atlas_normal.png",
        "normal_mode": "RGB",
        "normal_strength": 2.4,
    },
    {
        "atlas": "enemies_atlas.png",
        "normal": "enemies_atlas_normal.png",
        "normal_mode": "RGBA",
        "normal_strength": 2.2,
    },
    {
        "atlas": "heroes_party_atlas.png",
        "normal": "heroes_party_atlas_normal.png",
        "normal_mode": "RGBA",
        "normal_strength": 2.2,
    },
    {
        "atlas": "morgana_no_hat.png",
        "normal": None,
        "normal_mode": None,
        "normal_strength": 2.2,
    },
]

NEIGHBORS_4 = ((-1, 0), (1, 0), (0, -1), (0, 1))
NEIGHBORS_8 = (
    (-1, -1), (0, -1), (1, -1),
    (-1, 0),           (1, 0),
    (-1, 1),  (0, 1),  (1, 1),
)


def pixel_luma(r: int, g: int, b: int) -> float:
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def pixel_sat(r: int, g: int, b: int) -> float:
    mx = max(r, g, b)
    if mx <= 0:
        return 0.0
    return (mx - min(r, g, b)) / mx


def compute_ring_masks(alpha_bytes: bytes, w: int, h: int, radius: int) -> List[bytes]:
    """Return ring masks [d1, d2, ..., dr] where byte != 0 iff alpha > 0 and
    Chebyshev distance to nearest alpha==0 pixel is <= k (via Pillow MaxFilter)."""
    a_img = Image.frombytes("L", (w, h), alpha_bytes)
    t_img = a_img.point(lambda v: 255 if v == 0 else 0)
    rings: List[bytes] = []
    for k in range(1, radius + 1):
        d = t_img.filter(ImageFilter.MaxFilter(2 * k + 1))
        rings.append(d.tobytes())
    return rings


def measure_fringe(rgba: bytearray, w: int, h: int, luma_thr: float = 185.0, sat_thr: float = 0.22) -> Dict[str, float]:
    n = w * h
    alpha = bytes(rgba[i * 4 + 3] for i in range(n))
    d1, d2 = compute_ring_masks(alpha, w, h, 2)

    opaque_total = 0
    semi_total = 0
    ring1_total = 0
    ring1_fringe = 0
    ring2_total = 0
    ring2_fringe = 0

    for i in range(n):
        a = rgba[i * 4 + 3]
        if a == 0:
            continue
        if a == 255:
            opaque_total += 1
        else:
            semi_total += 1
        if not d2[i]:
            continue
        r = rgba[i * 4]
        g = rgba[i * 4 + 1]
        b = rgba[i * 4 + 2]
        luma = pixel_luma(r, g, b)
        sat = pixel_sat(r, g, b)
        is_fringe = (luma > luma_thr and sat < sat_thr)
        ring2_total += 1
        if is_fringe:
            ring2_fringe += 1
        if d1[i]:
            ring1_total += 1
            if is_fringe:
                ring1_fringe += 1

    return {
        "opaque_pixels": opaque_total,
        "semi_pixels": semi_total,
        "fg_pixels": opaque_total + semi_total,
        "ring1_total": ring1_total,
        "ring1_fringe": ring1_fringe,
        "ring1_pct": (100.0 * ring1_fringe / ring1_total) if ring1_total else 0.0,
        "ring2_total": ring2_total,
        "ring2_fringe": ring2_fringe,
        "ring2_pct": (100.0 * ring2_fringe / ring2_total) if ring2_total else 0.0,
    }


def is_warm_flame_color(r: int, g: int, b: int) -> bool:
    # Blazing red-orange fire (matches Alaric's sword flames while excluding
    # glossy maroon chitin like inseto_carne where R-G ~ 65..80, R-B ~ 67..85).
    return r >= 200 and (r - g) >= 95 and (r - b) >= 110


def is_flame_white_seed(r: int, g: int, b: int) -> bool:
    # Matches pure #FFFFFF or JPEG-contaminated pinkish-white adjacent to red flame,
    # while excluding yellow/orange hot flame cores where (g - b) is large (> 20).
    mn = min(r, g, b)
    if mn < 185:
        return False
    if (g - b) > 20 or (b - g) > 12:
        return False
    if r < g - 8:
        return False
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
    return luma >= 205.0 and (r - b) <= 68


def is_flame_pink_transition(r: int, g: int, b: int) -> bool:
    # Pinkish-white AA fringe between red flame and #FFFFFF background.
    # Hot orange/yellow core has g - b >= 22..80 and is never touched.
    # Dark sword steel / ink has r < 155 and is never touched.
    if r < 155:
        return False
    mn = min(r, g, b)
    if mn < 125:
        return False
    if (g - b) > 20 or (b - g) > 12:
        return False
    if r < g - 6:
        return False
    return (0.2126 * r + 0.7152 * g + 0.0722 * b) >= 145.0


def is_dark_hole_white(r: int, g: int, b: int) -> bool:
    # Strict neutral/warm #FFFFFF white for enclosed holes inside tattered dark cloth.
    # Warm ivory bone/teeth (R-B ~ 28..33, G-B ~ 23..24), skin, AND cool bluish-silver
    # armor specular glints (B - R ~ +10..+20) are strictly excluded.
    mn = min(r, g, b)
    return (
        mn >= 185
        and (b - r) <= 5
        and (r - b) <= 16
        and abs(g - b) <= 12
        and (0.2126 * r + 0.7152 * g + 0.0722 * b) >= 200.0
    )


def unmix_against_white(
    cr: int, cg: int, cb: int, fr: float, fg: float, fb: float
) -> Tuple[int, int, int, float]:
    """Solve C = alpha * F + (1 - alpha) * W for W = (255, 255, 255)."""
    dr = fr - 255.0
    dg = fg - 255.0
    db = fb - 255.0
    denom = dr * dr + dg * dg + db * db
    if denom < 100.0:
        return cr, cg, cb, 1.0
    alpha = ((cr - 255.0) * dr + (cg - 255.0) * dg + (cb - 255.0) * db) / denom
    if alpha < 0.0:
        alpha = 0.0
    elif alpha > 1.0:
        alpha = 1.0
    if alpha <= 0.06:
        return int(round(fr)), int(round(fg)), int(round(fb)), 0.0
    # Recover pure foreground RGB (blend slightly toward reference flame F to tame JPEG chroma noise)
    nr = (cr - 255.0 * (1.0 - alpha)) / alpha
    ng = (cg - 255.0 * (1.0 - alpha)) / alpha
    nb = (cb - 255.0 * (1.0 - alpha)) / alpha
    mix_f = 0.38 if alpha > 0.45 else 0.72
    nr = nr * (1.0 - mix_f) + fr * mix_f
    ng = ng * (1.0 - mix_f) + fg * mix_f
    nb = nb * (1.0 - mix_f) + fb * mix_f
    return (
        max(0, min(255, int(round(nr)))),
        max(0, min(255, int(round(ng)))),
        max(0, min(255, int(round(nb)))),
        alpha,
    )


def remove_trapped_white_pockets(rgba: bytearray, w: int, h: int, verbose: bool = False) -> Dict[str, int]:
    """Remove enclosed #FFFFFF background pockets inside blazing red flames
    (expanding past the pink AA fringe to inspect the true material boundary,
    with white-matting unmix of the transition ring) and tiny pure-white holes
    trapped inside tattered dark cape fabric."""
    n = w * h
    flame_removed = 0
    flame_unmixed = 0
    flame_components = 0
    dark_hole_removed = 0
    dark_hole_unmixed = 0
    dark_hole_components = 0

    # --- Pass 1: Flame-enclosed white/pink background pockets (3 passes catch nested pockets) ---
    flame_removed_mask = bytearray(n)
    for _pass_idx in range(3):
        visited = bytearray(n)
        pass_removed = 0

        for i in range(n):
            if visited[i]:
                continue
            if rgba[i * 4 + 3] == 0:
                continue
            r, g, b = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
            if not is_flame_white_seed(r, g, b):
                continue
            q = deque([i])
            visited[i] = 1
            comp: List[int] = []
            direct_bnd = set()
            peak_luma = 0.0
            pure_white_cnt = 0
            touches_t = False
            while q:
                ci = q.popleft()
                comp.append(ci)
                cr, cg, cb = rgba[ci * 4], rgba[ci * 4 + 1], rgba[ci * 4 + 2]
                cl = 0.2126 * cr + 0.7152 * cg + 0.0722 * cb
                if cl > peak_luma:
                    peak_luma = cl
                if cr >= 242 and cg >= 238 and cb >= 236:
                    pure_white_cnt += 1
                cy, cx = divmod(ci, w)
                for dx, dy in NEIGHBORS_4:
                    nx, ny = cx + dx, cy + dy
                    if 0 <= nx < w and 0 <= ny < h:
                        ni = ny * w + nx
                        if rgba[ni * 4 + 3] == 0:
                            touches_t = True
                            continue
                        if visited[ni]:
                            continue
                        nr, ng, nb = rgba[ni * 4], rgba[ni * 4 + 1], rgba[ni * 4 + 2]
                        if is_flame_white_seed(nr, ng, nb):
                            visited[ni] = 1
                            q.append(ni)
                        else:
                            direct_bnd.add(ni)
            if not direct_bnd or peak_luma < 228.0:
                continue

            # Expand through up to 6px of pink-white AA fringe to reach true material boundary.
            # Never count white/pink transition pixels themselves in mat_bnd or neutral_bright_bnd.
            seen_aa = set(comp)
            aa_q: deque[Tuple[int, int]] = deque()
            mat_bnd = set()
            for bi in direct_bnd:
                br, bg, bb = rgba[bi * 4], rgba[bi * 4 + 1], rgba[bi * 4 + 2]
                if is_flame_pink_transition(br, bg, bb) or is_flame_white_seed(br, bg, bb):
                    seen_aa.add(bi)
                    aa_q.append((bi, 1))
                else:
                    mat_bnd.add(bi)
            while aa_q:
                ai, ad = aa_q.popleft()
                cy, cx = divmod(ai, w)
                for dx, dy in NEIGHBORS_4:
                    nx, ny = cx + dx, cy + dy
                    if 0 <= nx < w and 0 <= ny < h:
                        ni = ny * w + nx
                        if rgba[ni * 4 + 3] == 0 or ni in seen_aa:
                            continue
                        nr, ng, nb = rgba[ni * 4], rgba[ni * 4 + 1], rgba[ni * 4 + 2]
                        if is_flame_pink_transition(nr, ng, nb) or is_flame_white_seed(nr, ng, nb):
                            if ad < 6:
                                seen_aa.add(ni)
                                aa_q.append((ni, ad + 1))
                        else:
                            mat_bnd.add(ni)

            if not mat_bnd:
                continue
            flame_bnd = 0
            neutral_bright_bnd = 0
            for bi in mat_bnd:
                br, bg, bb = rgba[bi * 4], rgba[bi * 4 + 1], rgba[bi * 4 + 2]
                if is_warm_flame_color(br, bg, bb):
                    flame_bnd += 1
                elif (0.2126 * br + 0.7152 * bg + 0.0722 * bb) >= 160.0 and pixel_sat(br, bg, bb) < 0.14:
                    # Only count truly neutral/cool silver (hair/steel), not warm pinkish AA fringe
                    if (br - bb) <= 12:
                        neutral_bright_bnd += 1
            ratio = flame_bnd / len(mat_bnd)
            pure_ratio = pure_white_cnt / len(comp)
            is_huge_white_flame_pocket = (len(comp) >= 20 and peak_luma >= 250.0 and pure_ratio >= 0.12 and flame_bnd >= 5)
            is_big_white_pocket = (len(comp) >= 12 and peak_luma >= 238.0 and flame_bnd >= 5 and ratio >= 0.14)
            is_med_flame_pocket = (flame_bnd >= 3 and ratio >= 0.28)
            is_edge_flame_pocket = (touches_t and peak_luma >= 235.0 and flame_bnd >= 2 and ratio >= 0.22)
            is_tiny_flame_pocket = (len(comp) <= 20 and flame_bnd >= 2 and ratio >= 0.45 and peak_luma >= 236.0)
            is_flame_white_speck = (len(comp) >= 6 and peak_luma >= 240.0 and touches_t and flame_bnd >= 1)
            maybe_enclosed_near_flame = (len(comp) >= 6 and peak_luma >= 242.0 and pure_white_cnt >= 2 and neutral_bright_bnd <= 3)
            if is_huge_white_flame_pocket or is_big_white_pocket or is_med_flame_pocket or is_edge_flame_pocket or is_tiny_flame_pocket or is_flame_white_speck or maybe_enclosed_near_flame:
                # Guard Alaric's silver hair & cool steel highlights: check 10px halo around seed pixel
                # to ensure blazing flame actually dominates over cool silver hair.
                cy0, cx0 = divmod(comp[0], w)
                fb_10 = 0
                hair_10 = 0
                for dy in range(-10, 11):
                    ny = cy0 + dy
                    if 0 <= ny < h:
                        row = ny * w
                        for dx in range(-10, 11):
                            nx = cx0 + dx
                            if 0 <= nx < w:
                                ni = row + nx
                                if rgba[ni * 4 + 3] >= 150:
                                    nr, ng, nb = rgba[ni * 4], rgba[ni * 4 + 1], rgba[ni * 4 + 2]
                                    if is_warm_flame_color(nr, ng, nb):
                                        fb_10 += 1
                                    else:
                                        nl = 0.2126 * nr + 0.7152 * ng + 0.0722 * nb
                                        if 145.0 <= nl <= 220.0 and pixel_sat(nr, ng, nb) < 0.12 and (nr - nb) <= 10:
                                            hair_10 += 1
                matched_base = (
                    is_huge_white_flame_pocket
                    or is_big_white_pocket
                    or is_med_flame_pocket
                    or is_edge_flame_pocket
                    or is_tiny_flame_pocket
                )
                matched_speck = (is_flame_white_speck and fb_10 >= 12 and hair_10 <= fb_10 // 2)
                matched_enclosed = (maybe_enclosed_near_flame and fb_10 >= 25 and hair_10 <= max(10, fb_10 // 3))
                if not (matched_base or matched_speck or matched_enclosed):
                    continue
                if fb_10 < 10 or (neutral_bright_bnd > max(6, flame_bnd) and fb_10 < hair_10):
                    continue
                flame_components += 1
                if verbose:
                    print(f"    [flame-pocket] pos=({cx0},{cy0}) area={len(comp)} peak={peak_luma:.1f} pure={pure_white_cnt} fb={flame_bnd}/{len(mat_bnd)} fb10={fb_10}")
                for ci in comp:
                    rgba[ci * 4 + 3] = 0
                    flame_removed_mask[ci] = 1
                    flame_removed += 1
                    pass_removed += 1
        if pass_removed == 0:
            break

    # Unmix pinkish-white transition ring up to 4px around every knocked-out flame pocket
    if flame_removed > 0:
        warm_dist = bytearray(n)  # 0 = unvisited, else dist+1
        warm_rgb = bytearray(n * 3)
        wq: deque[int] = deque()
        for i in range(n):
            if rgba[i * 4 + 3] >= 128 and is_warm_flame_color(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]):
                warm_dist[i] = 1
                warm_rgb[i * 3] = rgba[i * 4]
                warm_rgb[i * 3 + 1] = rgba[i * 4 + 1]
                warm_rgb[i * 3 + 2] = rgba[i * 4 + 2]
                wq.append(i)
        while wq:
            ci = wq.popleft()
            cd = warm_dist[ci]
            if cd >= 12:
                continue
            cy, cx = divmod(ci, w)
            cr0, cg0, cb0 = warm_rgb[ci * 3], warm_rgb[ci * 3 + 1], warm_rgb[ci * 3 + 2]
            for dx, dy in NEIGHBORS_8:
                nx, ny = cx + dx, cy + dy
                if 0 <= nx < w and 0 <= ny < h:
                    ni = ny * w + nx
                    if warm_dist[ni] == 0:
                        warm_dist[ni] = cd + 1
                        warm_rgb[ni * 3] = cr0
                        warm_rgb[ni * 3 + 1] = cg0
                        warm_rgb[ni * 3 + 2] = cb0
                        wq.append(ni)

        # Expand 5px from flame_removed_mask into foreground pinkish-white halo pixels ONLY
        # (never darken metallic sword blade or dark ink!)
        fr_mask_img = Image.frombytes("L", (w, h), bytes(255 if v else 0 for v in flame_removed_mask))
        near_removed = fr_mask_img.filter(ImageFilter.MaxFilter(11)).tobytes()
        for i in range(n):
            if not near_removed[i]:
                continue
            ca = rgba[i * 4 + 3]
            if ca == 0:
                continue
            if warm_dist[i] == 0 or warm_dist[i] > 10:
                continue
            cr, cg, cb = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
            if is_flame_pink_transition(cr, cg, cb) or (min(cr, cg, cb) >= 180 and pixel_sat(cr, cg, cb) < 0.32 and (cg - cb) <= 20):
                fr, fg, fb = warm_rgb[i * 3], warm_rgb[i * 3 + 1], warm_rgb[i * 3 + 2]
                nr, ng, nb, na_f = unmix_against_white(cr, cg, cb, fr, fg, fb)
                new_a = int(round(ca * na_f))
                if new_a <= 14:
                    rgba[i * 4 + 3] = 0
                    flame_removed += 1
                else:
                    rgba[i * 4] = nr
                    rgba[i * 4 + 1] = ng
                    rgba[i * 4 + 2] = nb
                    rgba[i * 4 + 3] = new_a
                    flame_unmixed += 1

    # Outer-border pinkish-white flame edge unmix (only near blazing fire!)
    alpha_now = bytes(rgba[i * 4 + 3] for i in range(n))
    (d3,) = compute_ring_masks(alpha_now, w, h, 3)[-1:]
    for i in range(n):
        if not d3[i]:
            continue
        ca = rgba[i * 4 + 3]
        if ca == 0:
            continue
        cr, cg, cb = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
        if not is_flame_pink_transition(cr, cg, cb):
            continue
        cy, cx = divmod(i, w)
        fr_sum = fg_sum = fb_sum = f_cnt = 0
        other_bright = 0
        for dy in range(-4, 5):
            ny = cy + dy
            if 0 <= ny < h:
                row = ny * w
                for dx in range(-4, 5):
                    nx = cx + dx
                    if 0 <= nx < w:
                        ni = row + nx
                        if rgba[ni * 4 + 3] >= 180:
                            nr, ng, nb = rgba[ni * 4], rgba[ni * 4 + 1], rgba[ni * 4 + 2]
                            if is_warm_flame_color(nr, ng, nb):
                                fr_sum += nr; fg_sum += ng; fb_sum += nb; f_cnt += 1
                            elif (0.2126 * nr + 0.7152 * ng + 0.0722 * nb) > 165.0 and pixel_sat(nr, ng, nb) < 0.22:
                                other_bright += 1
        if f_cnt >= 3 and other_bright <= 3:
            ref_r, ref_g, ref_b = fr_sum / f_cnt, fg_sum / f_cnt, fb_sum / f_cnt
            nr, ng, nb, na_f = unmix_against_white(cr, cg, cb, ref_r, ref_g, ref_b)
            new_a = int(round(ca * na_f))
            if new_a <= 14:
                rgba[i * 4 + 3] = 0
                flame_removed += 1
            else:
                rgba[i * 4] = nr
                rgba[i * 4 + 1] = ng
                rgba[i * 4 + 2] = nb
                rgba[i * 4 + 3] = new_a
                flame_unmixed += 1

    # --- Pass 2: Tiny neutral pure-white cutout holes trapped inside dark cloth/cape ---
    # Inspect the outer 2-3px ring behind any 1px grey AA fringe so cape tatters with
    # warm dark edges are cleaned while eye sclera, teeth, bone, hair, and armor stay untouched.
    visited3 = bytearray(n)
    hole_removed_mask = bytearray(n)
    for i in range(n):
        if visited3[i] or rgba[i * 4 + 3] == 0:
            continue
        r, g, b = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
        if not is_dark_hole_white(r, g, b):
            continue
        q = deque([i])
        visited3[i] = 1
        comp = []
        comp_set = set()
        peak_luma = 0.0
        min_x, max_x, min_y, max_y = w, 0, h, 0
        while q:
            ci = q.popleft()
            comp.append(ci)
            comp_set.add(ci)
            cl = 0.2126 * rgba[ci * 4] + 0.7152 * rgba[ci * 4 + 1] + 0.0722 * rgba[ci * 4 + 2]
            if cl > peak_luma:
                peak_luma = cl
            cy, cx = divmod(ci, w)
            if cx < min_x: min_x = cx
            if cx > max_x: max_x = cx
            if cy < min_y: min_y = cy
            if cy > max_y: max_y = cy
            for dx, dy in NEIGHBORS_4:
                nx, ny = cx + dx, cy + dy
                if 0 <= nx < w and 0 <= ny < h:
                    ni = ny * w + nx
                    if rgba[ni * 4 + 3] == 0 or visited3[ni]:
                        continue
                    nr, ng, nb = rgba[ni * 4], rgba[ni * 4 + 1], rgba[ni * 4 + 2]
                    if is_dark_hole_white(nr, ng, nb):
                        visited3[ni] = 1
                        q.append(ni)
        if not (1 <= len(comp) <= 180) or peak_luma < 244.0:
            continue

        # Measure outer ring (dist 2..4 from bbox of hole, excluding component & immediate grey AA)
        ring_tot = 0
        dark_cnt = 0
        skin_cnt = 0
        bright_other_cnt = 0
        luma_list: List[float] = []
        for ry in range(max(0, min_y - 4), min(h, max_y + 5)):
            for rx in range(max(0, min_x - 4), min(w, max_x + 5)):
                ni = ry * w + rx
                if ni in comp_set or rgba[ni * 4 + 3] < 160:
                    continue
                # Skip immediate 1px AA transition right next to hole when checking cloth darkness
                dx_box = max(min_x - rx, 0, rx - max_x)
                dy_box = max(min_y - ry, 0, ry - max_y)
                d_box = max(dx_box, dy_box)
                if d_box < 2:
                    continue
                sr, sg, sb = rgba[ni * 4], rgba[ni * 4 + 1], rgba[ni * 4 + 2]
                sl = 0.2126 * sr + 0.7152 * sg + 0.0722 * sb
                ss = pixel_sat(sr, sg, sb)
                ring_tot += 1
                luma_list.append(sl)
                if sl < 108.0 and ss < 0.48:
                    dark_cnt += 1
                if sl >= 145.0 and sr > sg > sb and (sr - sb) >= 18 and (sg - sb) >= 5:
                    skin_cnt += 1
                if sl >= 155.0 and not is_dark_hole_white(sr, sg, sb):
                    bright_other_cnt += 1
        if ring_tot < 8:
            # Tiny outer edge dust speck (e.g. Morgana (255,255,255,1)) handled by dust cleanup
            continue
        luma_list.sort()
        med_ring = luma_list[len(luma_list) // 2]
        if (dark_cnt / ring_tot) < 0.72 or med_ring >= 88.0:
            continue
        if skin_cnt >= 5 or bright_other_cnt >= 10:
            continue

        dark_hole_components += 1
        cy0, cx0 = divmod(comp[0], w)
        if verbose:
            print(f"    [cape-hole] pos=({cx0},{cy0}) area={len(comp)} peak={peak_luma:.1f} dark={dark_cnt}/{ring_tot} med={med_ring:.1f}")
        for ci in comp:
            rgba[ci * 4 + 3] = 0
            hole_removed_mask[ci] = 1
            dark_hole_removed += 1

    # Softly unmix the 1px grey AA halo right around removed dark holes
    if dark_hole_removed > 0:
        hm_img = Image.frombytes("L", (w, h), bytes(255 if v else 0 for v in hole_removed_mask))
        near_h = hm_img.filter(ImageFilter.MaxFilter(5)).tobytes()
        for i in range(n):
            if not near_h[i] or rgba[i * 4 + 3] == 0:
                continue
            cr, cg, cb, ca = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2], rgba[i * 4 + 3]
            if (0.2126 * cr + 0.7152 * cg + 0.0722 * cb) >= 112.0 and pixel_sat(cr, cg, cb) < 0.25:
                cy, cx = divmod(i, w)
                dr_s = dg_s = db_s = cnt = 0
                for dy in range(-2, 3):
                    ny = cy + dy
                    if 0 <= ny < h:
                        for dx in range(-2, 3):
                            nx = cx + dx
                            if 0 <= nx < w:
                                ni = ny * w + nx
                                if rgba[ni * 4 + 3] >= 200 and (0.2126 * rgba[ni * 4] + 0.7152 * rgba[ni * 4 + 1] + 0.0722 * rgba[ni * 4 + 2]) < 100.0:
                                    dr_s += rgba[ni * 4]; dg_s += rgba[ni * 4 + 1]; db_s += rgba[ni * 4 + 2]; cnt += 1
                if cnt > 0:
                    nr, ng, nb, na_f = unmix_against_white(cr, cg, cb, dr_s / cnt, dg_s / cnt, db_s / cnt)
                    new_a = int(round(ca * na_f))
                    if new_a <= 14:
                        rgba[i * 4 + 3] = 0
                        dark_hole_removed += 1
                    else:
                        rgba[i * 4] = nr
                        rgba[i * 4 + 1] = ng
                        rgba[i * 4 + 2] = nb
                        rgba[i * 4 + 3] = new_a
                        dark_hole_unmixed += 1

    return {
        "flame_components": flame_components,
        "flame_removed": flame_removed,
        "flame_unmixed": flame_unmixed,
        "dark_hole_components": dark_hole_components,
        "dark_hole_removed": dark_hole_removed,
        "dark_hole_unmixed": dark_hole_unmixed,
    }


def defringe_border_ring(rgba: bytearray, w: int, h: int, ring_radius: int = 3) -> Dict[str, int]:
    """Border-ring (up to 3px from alpha==0) cutout dust cleanup, nearest-neighbor
    color decontamination, and gentle alpha feathering on white/grey JPEG halos."""
    n = w * h
    alpha0 = bytes(rgba[i * 4 + 3] for i in range(n))
    rings = compute_ring_masks(alpha0, w, h, ring_radius)
    d1, d2, d_max = rings[0], rings[1], rings[-1]

    # Step 1: Drop isolated ultra-low-alpha bright white dust specks (e.g. Morgana (255,255,255,1))
    dust_removed = 0
    for i in range(n):
        if not d1[i]:
            continue
        a = rgba[i * 4 + 3]
        if 0 < a <= 16:
            r, g, b = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
            if pixel_luma(r, g, b) > 155.0 and pixel_sat(r, g, b) < 0.28:
                rgba[i * 4 + 3] = 0
                dust_removed += 1

    # Recompute ring masks after dust cleanup
    alpha1 = bytes(rgba[i * 4 + 3] for i in range(n))
    rings = compute_ring_masks(alpha1, w, h, ring_radius)
    d1, d2, d_max = rings[0], rings[1], rings[-1]

    # Step 2: Build clean interior opaque mask & nearest-neighbor color field from clean interior
    is_clean_interior = bytearray(n)
    nn_dist = bytearray(n)
    nn_rgb = bytearray(n * 3)
    q: deque[int] = deque()

    # Pass A: preferred core opaque interior (>= 240 alpha and outside 2px ring, or low-luma ink on ring2)
    for i in range(n):
        a = rgba[i * 4 + 3]
        if a >= 235 and not d2[i]:
            is_clean_interior[i] = 1
            nn_dist[i] = 1
            nn_rgb[i * 3] = rgba[i * 4]
            nn_rgb[i * 3 + 1] = rgba[i * 4 + 1]
            nn_rgb[i * 3 + 2] = rgba[i * 4 + 2]
            q.append(i)

    # Pass B: handle thin strokes (twigs, sparks, hair tips) whose interior sits inside d2
    for i in range(n):
        if is_clean_interior[i]:
            continue
        a = rgba[i * 4 + 3]
        if a >= 200 and not d1[i]:
            r, g, b = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
            # Exclude obvious bright white residue as a seed
            if not (pixel_luma(r, g, b) > 215.0 and pixel_sat(r, g, b) < 0.16):
                is_clean_interior[i] = 1
                nn_dist[i] = 1
                nn_rgb[i * 3] = r
                nn_rgb[i * 3 + 1] = g
                nn_rgb[i * 3 + 2] = b
                q.append(i)

    # Pass C: ultra-thin 1-2px dark strokes or bright silver/colored strokes
    for i in range(n):
        if is_clean_interior[i]:
            continue
        a = rgba[i * 4 + 3]
        if a >= 180:
            r, g, b = rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]
            if pixel_luma(r, g, b) <= 185.0 or pixel_sat(r, g, b) >= 0.22:
                nn_dist[i] = 1
                nn_rgb[i * 3] = r
                nn_rgb[i * 3 + 1] = g
                nn_rgb[i * 3 + 2] = b
                q.append(i)

    # BFS outward up to 8px to get nearest clean interior color
    while q:
        ci = q.popleft()
        cd = nn_dist[ci]
        if cd >= 8:
            continue
        cy, cx = divmod(ci, w)
        cr0, cg0, cb0 = nn_rgb[ci * 3], nn_rgb[ci * 3 + 1], nn_rgb[ci * 3 + 2]
        for dx, dy in NEIGHBORS_8:
            nx, ny = cx + dx, cy + dy
            if 0 <= nx < w and 0 <= ny < h:
                ni = ny * w + nx
                if nn_dist[ni] == 0:
                    nn_dist[ni] = cd + 1
                    nn_rgb[ni * 3] = cr0
                    nn_rgb[ni * 3 + 1] = cg0
                    nn_rgb[ni * 3 + 2] = cb0
                    q.append(ni)

    # Step 3: Decontaminate border ring pixels (<= ring_radius px from alpha==0)
    # Copy original RGB/alpha for clean neighborhood averaging (avoids order bias)
    src = bytes(rgba)
    decontaminated = 0
    feathered = 0
    dropped = 0

    for i in range(n):
        if not d_max[i]:
            continue
        a = src[i * 4 + 3]
        if a == 0:
            continue
        r, g, b = src[i * 4], src[i * 4 + 1], src[i * 4 + 2]
        luma = pixel_luma(r, g, b)
        sat = pixel_sat(r, g, b)

        # Protect warm ivory bone/teeth and warm skin highlights when solidly opaque
        if a >= 230 and (g - b) >= 18 and (r - b) >= 24:
            continue
        if a >= 235 and r > g > b and (r - b) >= 18 and (g - b) >= 6 and luma < 245.0:
            continue

        # Compute mean luminance and RGB of nearby clean interior opaque neighbors
        cy, cx = divmod(i, w)
        sum_l = 0.0
        sum_r = sum_g = sum_b = 0.0
        cnt = 0
        for dy in range(-3, 4):
            ny = cy + dy
            if 0 <= ny < h:
                row = ny * w
                for dx in range(-3, 4):
                    if dx == 0 and dy == 0:
                        continue
                    nx = cx + dx
                    if 0 <= nx < w:
                        ni = row + nx
                        if is_clean_interior[ni]:
                            nr, ng, nb = src[ni * 4], src[ni * 4 + 1], src[ni * 4 + 2]
                            sum_l += pixel_luma(nr, ng, nb)
                            sum_r += nr; sum_g += ng; sum_b += nb
                            cnt += 1

        if cnt == 0:
            # Fallback to BFS nearest interior neighbor
            if nn_dist[i] == 0:
                continue
            avg_r = float(nn_rgb[i * 3])
            avg_g = float(nn_rgb[i * 3 + 1])
            avg_b = float(nn_rgb[i * 3 + 2])
            avg_l = pixel_luma(int(avg_r), int(avg_g), int(avg_b))
        else:
            avg_l = sum_l / cnt
            avg_r = sum_r / cnt
            avg_g = sum_g / cnt
            avg_b = sum_b / cnt

        # Halo detection: lighter than opaque interior average AND low saturation (white/grey JPEG halo)
        # Stricter on semi-transparent anti-aliased edge pixels; gentler on fully opaque pixels
        # to protect Alaric's silver hair, ghost wisps, and bone/armor rim highlights.
        is_d1 = bool(d1[i])
        is_d2 = bool(d2[i])
        luma_excess = luma - avg_l
        diff_thr = 10.0 if a < 225 else (16.0 if is_d1 else 22.0)

        # Also catch lingering pure-white/very-bright neutral fringe right on d1/d2 even next to silver hair
        # if it's almost pure white (luma > 225) and brighter than the local interior average.
        strong_white_edge = (is_d2 and luma > 220.0 and sat < 0.16 and luma_excess > 12.0)
        low_sat_halo = (luma_excess > diff_thr and sat < 0.24)
        # Catch grey/white AA fringe on dark outlines even if alpha is semi-transparent
        semi_white_halo = (a < 210 and luma > 125.0 and sat < 0.26 and luma_excess > 8.0)

        if not (strong_white_edge or low_sat_halo or semi_white_halo):
            continue

        # Target decontaminated RGB from nearest clean interior opaque pixel
        if nn_dist[i] > 0:
            tr, tg, tb = float(nn_rgb[i * 3]), float(nn_rgb[i * 3 + 1]), float(nn_rgb[i * 3 + 2])
        else:
            tr, tg, tb = avg_r, avg_g, avg_b

        # Avoid replacing with a pixel that is *even brighter* than current
        t_luma = pixel_luma(int(tr), int(tg), int(tb))
        if t_luma >= luma:
            if avg_l < luma:
                tr, tg, tb = avg_r, avg_g, avg_b
                t_luma = avg_l
            else:
                continue

        # Blend strength: full decontamination for semi-transparent or strong halo, smooth otherwise
        if a < 190 or luma_excess > 35.0 or strong_white_edge:
            blend = 1.0
        else:
            blend = min(1.0, max(0.55, (luma_excess - diff_thr + 12.0) / 30.0))

        nr = int(round(r * (1.0 - blend) + tr * blend))
        ng = int(round(g * (1.0 - blend) + tg * blend))
        nb = int(round(b * (1.0 - blend) + tb * blend))
        rgba[i * 4] = max(0, min(255, nr))
        rgba[i * 4 + 1] = max(0, min(255, ng))
        rgba[i * 4 + 2] = max(0, min(255, nb))
        decontaminated += 1

        # Gentle alpha attenuation / 0.5-1px feathering on white-contaminated outer pixels
        if is_d1 and (luma_excess > 28.0 or (a < 200 and luma > 165.0)):
            # Estimate residual white contamination ratio
            denom = max(20.0, 255.0 - t_luma)
            white_frac = min(1.0, max(0.0, (luma - t_luma) / denom))
            if a <= 32 and white_frac > 0.55:
                rgba[i * 4 + 3] = 0
                dropped += 1
            else:
                atten = 1.0 - (0.38 * white_frac if a < 220 else 0.16 * white_frac)
                new_a = max(0, min(255, int(round(a * atten))))
                if new_a != a:
                    rgba[i * 4 + 3] = new_a
                    feathered += 1
        elif is_d2 and a < 190 and luma_excess > 25.0:
            denom = max(20.0, 255.0 - t_luma)
            white_frac = min(1.0, max(0.0, (luma - t_luma) / denom))
            new_a = max(0, min(255, int(round(a * (1.0 - 0.22 * white_frac)))))
            if new_a != a:
                rgba[i * 4 + 3] = new_a
                feathered += 1

    return {
        "dust_removed": dust_removed,
        "decontaminated": decontaminated,
        "feathered": feathered,
        "dropped_edge": dropped,
    }


def bleed_transparent_rgb(rgba: bytearray, w: int, h: int, max_dist: int = 16) -> int:
    """Nearest-neighbor RGB dilation from clean foreground pixels into alpha==0
    pixels so GPU/Vulkan/WebGL bilinear filtering and mipmaps never show a halo."""
    n = w * h
    visited = bytearray(n)
    q: deque[int] = deque()

    # Seed from pixels with meaningful alpha (>= 24) so ultra-faint edge residues don't bleed
    for i in range(n):
        a = rgba[i * 4 + 3]
        if a >= 24:
            visited[i] = 1
            q.append(i)
    # Fallback seed for any tiny faint wisps
    for i in range(n):
        if not visited[i] and rgba[i * 4 + 3] > 0:
            visited[i] = 1
            q.append(i)

    # Clear stray old RGB in unvisited alpha==0 pixels first
    for i in range(n):
        if rgba[i * 4 + 3] == 0:
            rgba[i * 4] = 0
            rgba[i * 4 + 1] = 0
            rgba[i * 4 + 2] = 0

    dist = bytearray(n)
    bled = 0
    while q:
        ci = q.popleft()
        cd = dist[ci]
        if cd >= max_dist:
            continue
        cy, cx = divmod(ci, w)
        cr, cg, cb = rgba[ci * 4], rgba[ci * 4 + 1], rgba[ci * 4 + 2]
        for dx, dy in NEIGHBORS_8:
            nx, ny = cx + dx, cy + dy
            if 0 <= nx < w and 0 <= ny < h:
                ni = ny * w + nx
                if not visited[ni]:
                    visited[ni] = 1
                    dist[ni] = cd + 1
                    rgba[ni * 4] = cr
                    rgba[ni * 4 + 1] = cg
                    rgba[ni * 4 + 2] = cb
                    # alpha stays 0
                    bled += 1
                    q.append(ni)

    return bled


def generate_sobel_normal_map(
    rgba: bytearray,
    w: int,
    h: int,
    strength: float = 2.2,
    mode: str = "RGBA",
    alpha_threshold: int = 16,
) -> Image.Image:
    """Compute a 3x3 Sobel tangent-space normal map strictly over the clean
    foreground mask (Neumann boundary clamping so transparent pixels never
    inject false silhouette spikes).

    Matches existing Blood Song normal map sign convention:
      gx = dL/dx > 0 => nx < 0   (normal leans toward dark)
      gy = dL/dy > 0 => ny < 0
    """
    n = w * h
    mask = bytearray(n)
    lum = [0.0] * n
    for i in range(n):
        a = rgba[i * 4 + 3]
        if a >= alpha_threshold:
            mask[i] = 1
            lum[i] = (0.2126 * rgba[i * 4] + 0.7152 * rgba[i * 4 + 1] + 0.0722 * rgba[i * 4 + 2]) / 255.0

    is_rgba = (mode.upper() == "RGBA")
    bpp = 4 if is_rgba else 3
    out = bytearray(n * bpp)

    # Fill flat neutral normal background
    if is_rgba:
        for i in range(n):
            o = i * 4
            out[o] = 128
            out[o + 1] = 128
            out[o + 2] = 255
            out[o + 3] = 0
    else:
        for i in range(n):
            o = i * 3
            out[o] = 128
            out[o + 1] = 128
            out[o + 2] = 255

    for y in range(h):
        ym1 = y - 1 if y > 0 else 0
        yp1 = y + 1 if y + 1 < h else h - 1
        row_m = ym1 * w
        row_c = y * w
        row_p = yp1 * w
        for x in range(w):
            ci = row_c + x
            if not mask[ci]:
                continue
            lc = lum[ci]
            xm1 = x - 1 if x > 0 else 0
            xp1 = x + 1 if x + 1 < w else w - 1

            # Neumann clamping on transparent neighbors so edges don't blow up
            i00 = row_m + xm1; l00 = lum[i00] if mask[i00] else lc
            i10 = row_m + x;   l10 = lum[i10] if mask[i10] else lc
            i20 = row_m + xp1; l20 = lum[i20] if mask[i20] else lc
            i01 = row_c + xm1; l01 = lum[i01] if mask[i01] else lc
            i21 = row_c + xp1; l21 = lum[i21] if mask[i21] else lc
            i02 = row_p + xm1; l02 = lum[i02] if mask[i02] else lc
            i12 = row_p + x;   l12 = lum[i12] if mask[i12] else lc
            i22 = row_p + xp1; l22 = lum[i22] if mask[i22] else lc

            gx = (l20 + 2.0 * l21 + l22) - (l00 + 2.0 * l01 + l02)
            gy = (l02 + 2.0 * l12 + l22) - (l00 + 2.0 * l10 + l20)

            nx = -gx * strength
            ny = -gy * strength
            nz = 1.0
            inv_len = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            nx *= inv_len
            ny *= inv_len
            nz *= inv_len

            o = ci * bpp
            out[o] = max(0, min(255, int(round((nx * 0.5 + 0.5) * 255.0))))
            out[o + 1] = max(0, min(255, int(round((ny * 0.5 + 0.5) * 255.0))))
            out[o + 2] = max(0, min(255, int(round((nz * 0.5 + 0.5) * 255.0))))
            if is_rgba:
                out[o + 3] = 255

    return Image.frombytes("RGBA" if is_rgba else "RGB", (w, h), bytes(out))


def process_atlas(
    atlas_path: Path,
    normal_path: Optional[Path] = None,
    normal_mode: Optional[str] = None,
    normal_strength: float = 2.2,
    bleed_dist: int = 16,
    ring_radius: int = 3,
    dry_run: bool = False,
    verbose: bool = False,
) -> Dict[str, object]:
    im = Image.open(atlas_path).convert("RGBA")
    w, h = im.size
    rgba = bytearray(im.tobytes())

    before = measure_fringe(rgba, w, h)

    pockets = remove_trapped_white_pockets(rgba, w, h, verbose=verbose)
    defringe = defringe_border_ring(rgba, w, h, ring_radius=ring_radius)
    bled = bleed_transparent_rgb(rgba, w, h, max_dist=bleed_dist)

    after = measure_fringe(rgba, w, h)

    if not dry_run:
        out_im = Image.frombytes("RGBA", (w, h), bytes(rgba))
        out_im.save(atlas_path, "PNG", optimize=True)
        if normal_path is not None:
            mode = normal_mode
            if mode is None:
                if normal_path.exists():
                    with Image.open(normal_path) as old_n:
                        mode = old_n.mode
                else:
                    mode = "RGBA"
            norm_im = generate_sobel_normal_map(rgba, w, h, strength=normal_strength, mode=mode)
            norm_im.save(normal_path, "PNG", optimize=True)

    return {
        "atlas": atlas_path.name,
        "size": [w, h],
        "normal": normal_path.name if normal_path else None,
        "normal_mode": normal_mode,
        "normal_strength": normal_strength if normal_path else None,
        "before": before,
        "after": after,
        "pockets": pockets,
        "defringe": defringe,
        "bled_alpha0_pixels": bled,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Defringe & color-decontaminate 2.5D painted sprite atlases.")
    parser.add_argument("--assets-dir", type=Path, default=DEFAULT_ASSETS_DIR, help="Assets directory for default targets")
    parser.add_argument("--input", type=Path, default=None, help="Process a single PNG instead of default Blood Song targets")
    parser.add_argument("--normal-out", type=Path, default=None, help="Optional Sobel normal output path (with --input)")
    parser.add_argument("--normal-mode", type=str, default=None, choices=("RGB", "RGBA"), help="Normal map mode override")
    parser.add_argument("--normal-strength", type=float, default=2.2, help="Sobel strength for --input")
    parser.add_argument("--bleed-dist", type=int, default=16, help="Color bleed distance into alpha==0 pixels")
    parser.add_argument("--ring-radius", type=int, default=3, help="Border ring radius for defringe decontamination")
    parser.add_argument("--dry-run", action="store_true", help="Compute stats without modifying files")
    parser.add_argument("--stats-json", type=Path, default=None, help="Optional path to save before/after metrics JSON")
    parser.add_argument("--verbose", action="store_true", help="Log individual removed dark-cloth holes")
    args = parser.parse_args()

    results: List[Dict[str, object]] = []
    if args.input is not None:
        res = process_atlas(
            atlas_path=args.input,
            normal_path=args.normal_out,
            normal_mode=args.normal_mode,
            normal_strength=args.normal_strength,
            bleed_dist=args.bleed_dist,
            ring_radius=args.ring_radius,
            dry_run=args.dry_run,
            verbose=args.verbose,
        )
        results.append(res)
    else:
        for t in DEFAULT_TARGETS:
            ap = args.assets_dir / t["atlas"]
            np = (args.assets_dir / t["normal"]) if t["normal"] else None
            res = process_atlas(
                atlas_path=ap,
                normal_path=np,
                normal_mode=t["normal_mode"],
                normal_strength=t["normal_strength"],
                bleed_dist=args.bleed_dist,
                ring_radius=args.ring_radius,
                dry_run=args.dry_run,
                verbose=args.verbose,
            )
            results.append(res)

    for r in results:
        b = r["before"]
        a = r["after"]
        p = r["pockets"]
        d = r["defringe"]
        print(
            f"{r['atlas']} ({r['size'][0]}x{r['size'][1]}): "
            f"ring2 fringe {b['ring2_fringe']}/{b['ring2_total']} ({b['ring2_pct']:.2f}%) "
            f"-> {a['ring2_fringe']}/{a['ring2_total']} ({a['ring2_pct']:.2f}%) | "
            f"ring1 {b['ring1_pct']:.2f}% -> {a['ring1_pct']:.2f}% | "
            f"flame_pockets={p['flame_components']}(-{p['flame_removed']}px, unmix={p['flame_unmixed']}px) "
            f"cape_holes={p['dark_hole_components']}(-{p['dark_hole_removed']}px, unmix={p['dark_hole_unmixed']}px) "
            f"dust=-{d['dust_removed']}px decon={d['decontaminated']}px feather={d['feathered']}px drop={d['dropped_edge']}px "
            f"bleed={r['bled_alpha0_pixels']}px"
        )
        if r["normal"]:
            print(f"  -> normal: {r['normal']} (mode={r['normal_mode']}, strength={r['normal_strength']})")

    if args.stats_json is not None:
        args.stats_json.write_text(json.dumps(results, indent=2), encoding="utf-8")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
