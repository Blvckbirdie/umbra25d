#!/usr/bin/env python3
"""
Deterministic 12-frame Alaric von Kreiger sprite sheet, tangent-space normal map,
and FlipbookClip v1 sidecar JSON generator for Blood Song (Umbra25D Stage 5).

Outputs in games/blood_song/assets/:
  - alaric_locomotion.png        (1536x1440, 12x9 grid of 128x160)
  - alaric_locomotion_normal.png (1536x1440, tangent-space normals, flat {128,128,255,255} on transparent)
  - alaric_combat.png            (1536x1600, 12x10 grid of 128x160)
  - alaric_combat_normal.png     (1536x1600, tangent-space normals, flat {128,128,255,255} on transparent)
  - alaric_<movement>.json       (19 FlipbookClip v1 sidecars)
"""

import json
import math
import os
from pathlib import Path
from PIL import Image, ImageDraw

FRAME_W = 128
FRAME_H = 160
FRAMES_PER_CLIP = 12
PIVOT = [0.5, 1.0]

# Canon Blood Song / Symphony of Blood palette for Alaric von Kreiger
COL_INK = (13, 11, 18, 255)            # #0D0B12 Demon Slayer strong ink outline
COL_SKIN = (216, 205, 184, 255)        # #D8CDB8 pale skin
COL_SKIN_SHAD = (176, 162, 142, 255)
COL_HAIR = (238, 235, 228, 255)        # long white hair
COL_HAIR_SHAD = (196, 192, 186, 255)
COL_TUNIC = (31, 26, 43, 255)          # #1F1A2B dark gothic tunic
COL_TUNIC_HI = (58, 51, 72, 255)       # #3A3348 tunic trim/highlight
COL_CAPE = (17, 14, 24, 255)           # #110E18 flowing black cape
COL_CAPE_HI = (36, 30, 50, 255)
COL_SILVER = (154, 160, 174, 255)      # #9AA0AE old silver armor/hilt
COL_SILVER_HI = (210, 216, 228, 255)
COL_SILVER_SHAD = (92, 97, 112, 255)
COL_BLADE = (218, 226, 238, 255)
COL_BLADE_EDGE = (244, 248, 255, 255)
COL_CRIMSON = (230, 46, 61, 255)       # #E62E3D crimson aura/slash
COL_CRIMSON_HI = (255, 115, 126, 255)
COL_CRIMSON_DARK = (148, 20, 32, 255)

LOCOMOTION_CLIPS = [
    ("idle",        "loop",  9,  {0: ["breath_in"], 6: ["breath_out"]}),
    ("run",         "loop",  5,  {2: ["footstep"], 8: ["footstep"]}),
    ("jump",        "once",  4,  {0: ["jump_launch"]}),
    ("double_jump", "once",  4,  {0: ["double_jump_burst"], 4: ["cape_snap"]}),
    ("fall",        "loop",  6,  {0: ["air_fall"]}),
    ("dash",        "once",  3,  {0: ["dash_start"], 3: ["afterimage"], 7: ["dash_recover"]}),
    ("dodge",       "once",  3,  {0: ["backdash_start"], 5: ["iframe_peak"]}),
    ("hurt",        "once",  3,  {0: ["hurt_impact"], 8: ["hurt_recover"]}),
    ("death",       "once",  5,  {0: ["fatal_hit"], 7: ["collapse"], 11: ["fallen"]}),
]

COMBAT_CLIPS = [
    ("n1",          "once",  3,  {2: ["swing_start"], 5: ["hit_window"], 9: ["follow_through"]}),
    ("n2",          "once",  3,  {2: ["swing_start"], 5: ["hit_window"], 9: ["follow_through"]}),
    ("n3",          "once",  4,  {3: ["swing_start"], 6: ["hit_window", "heavy_slash"], 10: ["recover"]}),
    ("atk_forward", "once",  3,  {1: ["lunge_start"], 5: ["hit_window", "thrust"], 10: ["recover"]}),
    ("atk_up",      "once",  4,  {2: ["launch_start"], 5: ["hit_window", "launcher"], 10: ["air_follow"]}),
    ("atk_down",    "once",  4,  {2: ["dive_start"], 6: ["hit_window", "ground_slam"], 10: ["recover"]}),
    ("slot1",       "once",  4,  {1: ["spin_start"], 3: ["hit_1"], 5: ["hit_2"], 7: ["hit_3"], 9: ["hit_4"]}),
    ("slot2",       "once",  4,  {1: ["charge_dash"], 4: ["hit_1"], 7: ["hit_2"], 10: ["recover"]}),
    ("slot3",       "once",  4,  {2: ["gather_aura"], 5: ["release_projectile"], 10: ["recover"]}),
    ("slot4",       "once",  5,  {1: ["ultimate_awaken"], 3: ["slash_1"], 6: ["slash_4"], 9: ["slash_8"], 11: ["sheathe"]}),
]


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


def rot_pt(cx, cy, length, angle_deg):
    rad = math.radians(angle_deg)
    return (cx + math.cos(rad) * length, cy + math.sin(rad) * length)


def encode_normal(nx, ny, nz):
    mag = math.sqrt(nx * nx + ny * ny + nz * nz)
    if mag < 1e-6:
        return (128, 128, 255, 255)
    nx /= mag
    ny /= mag
    nz /= mag
    r = int(clamp(128.0 + 127.0 * nx, 0, 255))
    g = int(clamp(128.0 + 127.0 * ny, 0, 255))
    b = int(clamp(128.0 + 127.0 * nz, 0, 255))
    return (r, g, b, 255)


class FrameCanvas:
    """Draws a single 128x160 Alaric frame + matching tangent-space normal map."""

    def __init__(self):
        self.albedo = Image.new("RGBA", (FRAME_W, FRAME_H), (0, 0, 0, 0))
        self.normal = Image.new("RGBA", (FRAME_W, FRAME_H), (128, 128, 255, 255))
        self.ad = ImageDraw.Draw(self.albedo)
        self.nd = ImageDraw.Draw(self.normal)

    def draw_capsule(self, p0, p1, radius, col, n_bias=(0.0, 0.0, 1.0), outline=True):
        x0, y0 = p0
        x1, y1 = p1
        dx = x1 - x0
        dy = y1 - y0
        length = math.hypot(dx, dy)
        if length < 1e-4:
            length = 1.0
            nx_perp, ny_perp = 1.0, 0.0
        else:
            nx_perp, ny_perp = -dy / length, dx / length

        if outline:
            r_out = radius + 1.6
            self.ad.line([p0, p1], fill=COL_INK, width=int(round(r_out * 2)))
            self.ad.ellipse([x0 - r_out, y0 - r_out, x0 + r_out, y0 + r_out], fill=COL_INK)
            self.ad.ellipse([x1 - r_out, y1 - r_out, x1 + r_out, y1 + r_out], fill=COL_INK)

        self.ad.line([p0, p1], fill=col, width=max(2, int(round(radius * 2))))
        self.ad.ellipse([x0 - radius, y0 - radius, x0 + radius, y0 + radius], fill=col)
        self.ad.ellipse([x1 - radius, y1 - radius, x1 + radius, y1 + radius], fill=col)

        # Cylindrical normal shading across capsule width (3 bands)
        for frac, scale in [(-0.65, -0.55), (0.0, 0.0), (0.65, 0.55)]:
            off_x = nx_perp * radius * frac
            off_y = ny_perp * radius * frac
            band_r = max(1.0, radius * 0.45)
            ncol = encode_normal(
                n_bias[0] + nx_perp * scale,
                n_bias[1] + ny_perp * scale,
                0.75 + 0.25 * (1.0 - abs(scale)),
            )
            q0 = (x0 + off_x, y0 + off_y)
            q1 = (x1 + off_x, y1 + off_y)
            self.nd.line([q0, q1], fill=ncol, width=max(1, int(round(band_r * 2))))

    def draw_poly(self, pts, col, ncol, outline=True):
        if outline:
            self.ad.polygon(pts, fill=col, outline=COL_INK, width=2)
        else:
            self.ad.polygon(pts, fill=col)
        self.nd.polygon(pts, fill=ncol)

    def draw_sphere(self, cx, cy, rx, ry, col, outline=True):
        if outline:
            self.ad.ellipse([cx - rx - 1.5, cy - ry - 1.5, cx + rx + 1.5, cy + ry + 1.5], fill=COL_INK)
        self.ad.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=col)
        # Hemisphere normal rings
        for s, nx_o, ny_o, nz_o in [(1.0, 0.15, -0.15, 0.72), (0.65, 0.08, -0.22, 0.90), (0.35, 0.0, -0.10, 0.98)]:
            self.nd.ellipse(
                [cx - rx * s, cy - ry * s, cx + rx * s, cy + ry * s],
                fill=encode_normal(nx_o, ny_o, nz_o),
            )


def eval_pose(movement, fi):
    """
    Returns locked-proportion Alaric pose parameters for (movement, frame_index 0..11).
    Feet anchor ~ y=152 on 128x160, facing RIGHT by default.
    """
    t = fi / float(FRAMES_PER_CLIP - 1)       # 0.0 .. 1.0
    ang = 2.0 * math.pi * (fi / float(FRAMES_PER_CLIP))  # periodic 0..2pi

    # Default standing pose (locked 6-head proportions: head~19px, torso~36px, legs~48px)
    p = {
        "hip_x": 62.0,
        "hip_y": 104.0,
        "torso_lean": 6.0,       # degrees forward
        "head_tilt": 2.0,
        "stride_f": 10.0,        # front foot x offset from hip
        "stride_b": -10.0,       # back foot x offset from hip
        "foot_fy": 152.0,
        "foot_by": 152.0,
        "knee_f_lift": 0.0,
        "knee_b_lift": 0.0,
        "arm_f_ang": 35.0,       # shoulder-to-elbow angle
        "fore_f_ang": -25.0,
        "arm_b_ang": 125.0,
        "fore_b_ang": 105.0,
        "sword_ang": -28.0,      # Alucard sword angle
        "sword_len": 46.0,
        "cape_wave": math.sin(ang) * 4.0,
        "cape_lift": 0.0,
        "hair_wave": math.sin(ang - 0.6) * 3.0,
        "slash_arc": None,       # (cx, cy, r_x, r_y, start_deg, end_deg, alpha)
        "aura_alpha": 0,
        "hurt_flash": False,
        "death_collapse": 0.0,
    }

    if movement == "idle":
        bob = math.sin(ang) * 2.2
        p["hip_y"] += bob
        p["torso_lean"] = 5.0 + math.sin(ang) * 2.5
        p["arm_f_ang"] = 38.0 + math.sin(ang) * 4.0
        p["sword_ang"] = -26.0 + math.cos(ang) * 4.5
        p["cape_wave"] = math.sin(ang) * 5.5
        p["hair_wave"] = math.sin(ang - 0.7) * 4.0
        p["aura_alpha"] = int(45 + 25 * math.sin(ang))

    elif movement == "run":
        s = math.sin(ang)
        c = math.cos(ang)
        p["hip_y"] = 105.0 + abs(c) * 4.0 - 2.0
        p["torso_lean"] = 22.0 + c * 3.0
        p["stride_f"] = s * 22.0
        p["stride_b"] = -s * 22.0
        p["foot_fy"] = 152.0 - max(0.0, -c) * 16.0
        p["foot_by"] = 152.0 - max(0.0, c) * 16.0
        p["arm_f_ang"] = 145.0 + s * 16.0
        p["fore_f_ang"] = 160.0 + s * 10.0
        p["arm_b_ang"] = 35.0 - s * 22.0
        p["sword_ang"] = 168.0 + s * 8.0 # sword swept back while sprinting
        p["cape_wave"] = -14.0 + math.sin(ang * 2.0) * 6.0
        p["cape_lift"] = 12.0
        p["hair_wave"] = -10.0 + math.cos(ang * 2.0) * 4.0
        p["aura_alpha"] = 60

    elif movement == "jump":
        rise = math.sin(t * math.pi * 0.5)
        p["hip_y"] = 106.0 - 16.0 * rise
        p["torso_lean"] = 12.0 - 8.0 * t
        p["stride_f"] = 10.0 - 4.0 * rise
        p["stride_b"] = -10.0 + 2.0 * rise
        p["foot_fy"] = p["hip_y"] + 34.0 - 6.0 * rise
        p["foot_by"] = p["hip_y"] + 42.0
        p["arm_f_ang"] = -15.0 - 25.0 * rise
        p["fore_f_ang"] = -35.0 - 20.0 * rise
        p["sword_ang"] = -55.0 - 20.0 * rise
        p["cape_lift"] = -8.0 - 10.0 * rise
        p["cape_wave"] = math.sin(t * 5.0) * 5.0
        p["aura_alpha"] = 70

    elif movement == "double_jump":
        spin = t * 360.0
        p["hip_y"] = 96.0 - 12.0 * math.sin(t * math.pi)
        p["torso_lean"] = 14.0 + 14.0 * math.sin(t * math.pi * 2.0)
        p["foot_fy"] = p["hip_y"] + 30.0
        p["foot_by"] = p["hip_y"] + 38.0
        p["arm_f_ang"] = -30.0 + spin * 0.25
        p["sword_ang"] = -80.0 + spin * 0.85
        p["cape_lift"] = -14.0 + 8.0 * math.cos(t * 6.0)
        p["cape_wave"] = math.sin(t * 8.0) * 9.0
        p["aura_alpha"] = int(140 * math.sin(t * math.pi) + 40)
        p["slash_arc"] = (64, int(p["hip_y"] + 12), 42, 18, 0, 320, int(180 * math.sin(t * math.pi)))

    elif movement == "fall":
        p["hip_y"] = 98.0 + math.sin(ang) * 2.0
        p["torso_lean"] = 8.0
        p["foot_fy"] = 142.0 + math.sin(ang) * 2.0
        p["foot_by"] = 148.0 - math.sin(ang) * 2.0
        p["arm_f_ang"] = -25.0 + math.sin(ang) * 6.0
        p["arm_b_ang"] = 155.0 + math.cos(ang) * 6.0
        p["sword_ang"] = -45.0 + math.sin(ang) * 5.0
        p["cape_lift"] = -24.0 + math.sin(ang * 2.0) * 4.0
        p["cape_wave"] = math.sin(ang * 2.0) * 8.0
        p["hair_wave"] = -12.0 + math.cos(ang) * 5.0
        p["aura_alpha"] = 50

    elif movement == "dash":
        surge = math.sin(t * math.pi)
        p["hip_x"] = 66.0 + 8.0 * surge
        p["hip_y"] = 108.0 + 4.0 * surge
        p["torso_lean"] = 34.0 * surge + 12.0
        p["stride_f"] = 20.0 * surge + 8.0
        p["stride_b"] = -24.0 * surge - 6.0
        p["arm_f_ang"] = 160.0
        p["fore_f_ang"] = 170.0
        p["sword_ang"] = 176.0
        p["cape_lift"] = 18.0 * surge + 6.0
        p["cape_wave"] = -18.0 * surge
        p["aura_alpha"] = int(190 * surge + 30)

    elif movement == "dodge":
        # Backdash / evasive crouch
        evade = math.sin(t * math.pi)
        p["hip_x"] = 58.0 - 8.0 * evade
        p["hip_y"] = 108.0 + 8.0 * evade
        p["torso_lean"] = -16.0 * evade
        p["stride_f"] = 16.0
        p["stride_b"] = -14.0
        p["arm_f_ang"] = 15.0 - 30.0 * evade
        p["sword_ang"] = -65.0 - 20.0 * evade
        p["cape_lift"] = 10.0 * evade
        p["aura_alpha"] = int(150 * evade + 20)

    elif movement == "hurt":
        recoil = math.sin(t * math.pi)
        p["hip_x"] = 58.0 - 6.0 * recoil
        p["hip_y"] = 105.0 + 3.0 * recoil
        p["torso_lean"] = -22.0 * recoil
        p["head_tilt"] = -18.0 * recoil
        p["arm_f_ang"] = 60.0 + 30.0 * recoil
        p["sword_ang"] = 30.0 + 40.0 * recoil
        p["hurt_flash"] = (fi in (0, 1, 3, 4))
        p["cape_wave"] = -10.0 * recoil

    elif movement == "death":
        c = t
        p["death_collapse"] = c
        p["hip_y"] = 104.0 + 42.0 * c
        p["hip_x"] = 62.0 - 10.0 * c
        p["torso_lean"] = -78.0 * c
        p["head_tilt"] = -25.0 * c
        p["foot_fy"] = 152.0
        p["foot_by"] = 152.0
        p["arm_f_ang"] = 35.0 + 65.0 * c
        p["sword_ang"] = -28.0 + 95.0 * c
        p["cape_wave"] = -6.0 * c + math.sin(t * math.pi * 2.0) * 2.5
        p["hair_wave"] = math.cos(t * math.pi * 2.0) * 2.0
        p["aura_alpha"] = int(max(0, 80 * (1.0 - c)))

    elif movement == "n1":
        # Diagonal downward slash
        sw = clamp((t - 0.15) / 0.55, 0.0, 1.0)
        p["hip_x"] = 62.0 + 6.0 * math.sin(t * math.pi)
        p["torso_lean"] = 10.0 + 18.0 * sw
        p["stride_f"] = 14.0 + 8.0 * sw
        p["arm_f_ang"] = -110.0 + 185.0 * sw
        p["fore_f_ang"] = -100.0 + 170.0 * sw
        p["sword_ang"] = -135.0 + 210.0 * sw
        p["cape_wave"] = math.sin(ang) * 5.0 - 6.0 * sw
        p["hair_wave"] = math.cos(ang) * 3.5
        p["aura_alpha"] = 130
        if 0.2 <= t <= 0.85:
            p["slash_arc"] = (76, 94, 42, 34, -85, 65, int(220 * math.sin((t - 0.2) / 0.65 * math.pi)))

    elif movement == "n2":
        # Reverse upward-horizontal cleave
        sw = clamp((t - 0.12) / 0.58, 0.0, 1.0)
        p["hip_x"] = 64.0 + 7.0 * math.sin(t * math.pi)
        p["torso_lean"] = 20.0 - 10.0 * sw
        p["stride_f"] = 18.0
        p["arm_f_ang"] = 75.0 - 165.0 * sw
        p["fore_f_ang"] = 65.0 - 155.0 * sw
        p["sword_ang"] = 85.0 - 205.0 * sw
        p["aura_alpha"] = 145
        if 0.18 <= t <= 0.85:
            p["slash_arc"] = (78, 92, 46, 30, -55, 75, int(230 * math.sin((t - 0.18) / 0.67 * math.pi)))

    elif movement == "n3":
        # Heavy finishing overhead crimson cleave
        sw = clamp((t - 0.18) / 0.52, 0.0, 1.0)
        p["hip_x"] = 62.0 + 10.0 * math.sin(t * math.pi)
        p["hip_y"] = 104.0 - 6.0 * math.sin(t * math.pi)
        p["torso_lean"] = -10.0 + 38.0 * sw
        p["stride_f"] = 16.0 + 12.0 * sw
        p["arm_f_ang"] = -135.0 + 215.0 * sw
        p["fore_f_ang"] = -125.0 + 205.0 * sw
        p["sword_ang"] = -155.0 + 235.0 * sw
        p["aura_alpha"] = 175
        if 0.22 <= t <= 0.90:
            p["slash_arc"] = (76, 98, 48, 44, -100, 75, int(250 * math.sin((t - 0.22) / 0.68 * math.pi)))

    elif movement == "atk_forward":
        # Forward lunge thrust
        lunge = math.sin(t * math.pi)
        p["hip_x"] = 60.0 + 12.0 * lunge
        p["hip_y"] = 106.0 + 4.0 * lunge
        p["torso_lean"] = 30.0 * lunge + 8.0
        p["stride_f"] = 22.0 * lunge + 10.0
        p["stride_b"] = -20.0 * lunge - 8.0
        p["arm_f_ang"] = 5.0
        p["fore_f_ang"] = 2.0
        p["sword_ang"] = 0.0
        p["sword_len"] = 52.0
        p["aura_alpha"] = int(180 * lunge + 40)
        if 0.2 <= t <= 0.85:
            p["slash_arc"] = (90, 92, 34, 10, -25, 25, int(235 * lunge))

    elif movement == "atk_up":
        # Rising launcher slash
        rise = math.sin(t * math.pi)
        p["hip_y"] = 104.0 - 18.0 * rise
        p["torso_lean"] = -12.0 * rise + 6.0
        p["foot_fy"] = p["hip_y"] + 42.0
        p["foot_by"] = p["hip_y"] + 46.0
        p["arm_f_ang"] = 45.0 - 165.0 * clamp(t / 0.65, 0.0, 1.0)
        p["fore_f_ang"] = 30.0 - 150.0 * clamp(t / 0.65, 0.0, 1.0)
        p["sword_ang"] = 60.0 - 175.0 * clamp(t / 0.65, 0.0, 1.0)
        p["aura_alpha"] = 175
        if 0.15 <= t <= 0.85:
            p["slash_arc"] = (74, int(p["hip_y"] - 10), 38, 46, -125, 15, int(240 * rise))

    elif movement == "atk_down":
        # Aerial/ground downward slam
        slam = clamp(t / 0.55, 0.0, 1.0)
        p["hip_y"] = 88.0 + 20.0 * slam
        p["torso_lean"] = 28.0 * slam
        p["foot_fy"] = min(152.0, p["hip_y"] + 44.0)
        p["foot_by"] = min(152.0, p["hip_y"] + 46.0)
        p["arm_f_ang"] = -120.0 + 205.0 * slam
        p["fore_f_ang"] = -110.0 + 195.0 * slam
        p["sword_ang"] = -130.0 + 220.0 * slam
        p["aura_alpha"] = 185
        if 0.30 <= t <= 0.95:
            p["slash_arc"] = (76, 128, 46, 22, -160, 20, int(245 * math.sin((t - 0.3) / 0.65 * math.pi)))

    elif movement == "slot1":
        # Corte Giratório (4-hit spinning whirlwind)
        spin = t * 720.0
        p["hip_y"] = 100.0 - 6.0 * math.sin(t * math.pi)
        p["torso_lean"] = 18.0 * math.cos(math.radians(spin))
        p["arm_f_ang"] = -20.0 + spin * 0.2
        p["sword_ang"] = -20.0 + spin
        p["cape_lift"] = -10.0
        p["cape_wave"] = math.sin(t * 10.0) * 12.0
        p["aura_alpha"] = 210
        p["slash_arc"] = (64, 96, 52, 24, 0, 355, int(235 * math.sin(t * math.pi)))

    elif movement == "slot2":
        # Investida Aprimorada (2-hit crimson dash-cleave)
        surge = math.sin(t * math.pi)
        p["hip_x"] = 60.0 + 14.0 * surge
        p["hip_y"] = 108.0 + 4.0 * surge
        p["torso_lean"] = 36.0 * surge + 10.0
        p["stride_f"] = 24.0 * surge + 8.0
        p["stride_b"] = -24.0 * surge - 8.0
        p["arm_f_ang"] = -10.0 + 50.0 * t
        p["sword_ang"] = -15.0 + 65.0 * t
        p["sword_len"] = 52.0
        p["aura_alpha"] = 220
        if 0.15 <= t <= 0.9:
            p["slash_arc"] = (84, 96, 42, 24, -45, 45, int(245 * surge))

    elif movement == "slot3":
        # Projétil Vermelho (blood wave cast)
        cast = clamp((t - 0.15) / 0.5, 0.0, 1.0)
        p["torso_lean"] = -10.0 + 30.0 * cast
        p["arm_f_ang"] = -90.0 + 100.0 * cast
        p["fore_f_ang"] = -80.0 + 90.0 * cast
        p["sword_ang"] = -110.0 + 115.0 * cast
        p["aura_alpha"] = 215
        if 0.25 <= t <= 0.95:
            p["slash_arc"] = (88, 92, 30, 38, -75, 75, int(245 * math.sin((t - 0.25) / 0.7 * math.pi)))

    elif movement == "slot4":
        # Ultimate (8-hit crimson storm)
        p["hip_y"] = 94.0 - 10.0 * math.sin(t * math.pi)
        p["torso_lean"] = 22.0 * math.sin(t * math.pi * 3.0)
        p["foot_fy"] = p["hip_y"] + 40.0
        p["foot_by"] = p["hip_y"] + 44.0
        p["arm_f_ang"] = -60.0 + 240.0 * t
        p["sword_ang"] = -140.0 + 480.0 * t
        p["cape_lift"] = -18.0
        p["cape_wave"] = math.sin(t * 14.0) * 14.0
        p["aura_alpha"] = 250
        p["slash_arc"] = (68, 92, 56, 48, -140, 160, int(255 * math.sin(t * math.pi)))

    return p


def render_alaric_frame(movement, fi):
    p = eval_pose(movement, fi)
    fc = FrameCanvas()

    hx, hy = p["hip_x"], p["hip_y"]
    lean_rad = math.radians(p["torso_lean"])
    torso_len = 34.0
    sh_x = hx + math.sin(lean_rad) * torso_len
    sh_y = hy - math.cos(lean_rad) * torso_len

    head_rad = math.radians(p["torso_lean"] + p["head_tilt"])
    head_cx = sh_x + math.sin(head_rad) * 12.0
    head_cy = sh_y - math.cos(head_rad) * 12.0

    # 1. Crimson Aura behind character
    if p["aura_alpha"] > 5:
        a = p["aura_alpha"]
        for r_off, al in [(32, a // 3), (22, a // 2)]:
            fc.ad.ellipse(
                [hx - r_off, sh_y - 12 - r_off * 0.6, hx + r_off, hy + 28],
                fill=(COL_CRIMSON[0], COL_CRIMSON[1], COL_CRIMSON[2], al),
            )

    # 2. Flowing Black Cape (behind torso)
    cape_top_x = sh_x - math.sin(lean_rad) * 3.0 - 4.0
    cape_top_y = sh_y + 2.0
    cape_mid_x = cape_top_x - 18.0 + p["cape_wave"] * 0.5
    cape_mid_y = cape_top_y + 34.0 + p["cape_lift"] * 0.4
    cape_bot_x = cape_top_x - 28.0 + p["cape_wave"]
    cape_bot_y = min(153.0, cape_top_y + 66.0 + p["cape_lift"])
    cape_pts = [
        (cape_top_x, cape_top_y),
        (sh_x + 4.0, sh_y + 4.0),
        (hx - 2.0, hy + 18.0),
        (cape_bot_x + 12.0, cape_bot_y - 4.0),
        (cape_bot_x, cape_bot_y),
        (cape_mid_x, cape_mid_y),
    ]
    fc.draw_poly(cape_pts, COL_CAPE, encode_normal(-0.35, -0.1, 0.85))
    # Cape fold highlight
    fc.ad.line([(cape_top_x - 1, cape_top_y + 6), (cape_mid_x + 4, cape_mid_y + 8), (cape_bot_x + 6, cape_bot_y - 4)], fill=COL_CAPE_HI, width=2)
    fc.nd.line([(cape_top_x - 1, cape_top_y + 6), (cape_mid_x + 4, cape_mid_y + 8)], fill=encode_normal(0.35, -0.1, 0.88), width=3)

    # 3. Back Arm
    eb_x, eb_y = rot_pt(sh_x - 2.0, sh_y + 4.0, 15.0, p["arm_b_ang"])
    hb_x, hb_y = rot_pt(eb_x, eb_y, 13.0, p["fore_b_ang"])
    fc.draw_capsule((sh_x - 2.0, sh_y + 4.0), (eb_x, eb_y), 3.2, COL_TUNIC)
    fc.draw_capsule((eb_x, eb_y), (hb_x, hb_y), 2.8, COL_SKIN_SHAD)

    # 4. Back Leg & Boot
    foot_bx = hx + p["stride_b"]
    foot_by = p["foot_by"]
    knee_bx = (hx + foot_bx) * 0.5 + 4.0
    knee_by = (hy + foot_by) * 0.5 - p["knee_b_lift"]
    fc.draw_capsule((hx - 2.0, hy), (knee_bx, knee_by), 4.2, COL_TUNIC)
    fc.draw_capsule((knee_bx, knee_by), (foot_bx, foot_by - 4.0), 3.4, COL_CAPE)
    fc.draw_capsule((foot_bx - 2.0, foot_by - 2.0), (foot_bx + 7.0, foot_by - 1.0), 3.0, COL_SILVER_SHAD)

    # 5. Front Leg & Boot
    foot_fx = hx + p["stride_f"]
    foot_fy = p["foot_fy"]
    knee_fx = (hx + foot_fx) * 0.5 + 6.0
    knee_fy = (hy + foot_fy) * 0.5 - p["knee_f_lift"]
    fc.draw_capsule((hx + 2.0, hy), (knee_fx, knee_fy), 4.4, COL_TUNIC_HI)
    fc.draw_capsule((knee_fx, knee_fy), (foot_fx, foot_fy - 4.0), 3.6, COL_TUNIC)
    fc.draw_capsule((foot_fx - 2.0, foot_fy - 2.0), (foot_fx + 8.0, foot_fy - 1.0), 3.2, COL_SILVER)

    # 6. Torso (Dark Gothic Tunic + Silver Belt/Pauldron)
    fc.draw_capsule((hx, hy - 2.0), (sh_x, sh_y + 2.0), 7.8, COL_TUNIC)
    # Tunic crimson/silver trim
    fc.ad.line([(hx + 2.0, hy - 3.0), (sh_x + 3.0, sh_y + 4.0)], fill=COL_TUNIC_HI, width=3)
    fc.ad.line([(hx - 7.0, hy - 1.0), (hx + 7.0, hy - 1.0)], fill=COL_SILVER, width=3)
    fc.ad.ellipse([hx - 2.0, hy - 3.0, hx + 4.0, hy + 2.0], fill=COL_CRIMSON)

    # 7. Long White Hair (back locks)
    hair_pts = [
        (head_cx - 4.0, head_cy - 6.0),
        (head_cx - 12.0 + p["hair_wave"] * 0.5, head_cy + 8.0),
        (head_cx - 16.0 + p["hair_wave"], head_cy + 24.0),
        (head_cx - 6.0 + p["hair_wave"] * 0.4, head_cy + 22.0),
        (head_cx + 2.0, head_cy + 6.0),
    ]
    fc.draw_poly(hair_pts, COL_HAIR_SHAD, encode_normal(-0.25, -0.1, 0.90))

    # 8. Head (Pale skin + crimson eye)
    fc.draw_sphere(head_cx, head_cy, 7.5, 8.8, COL_SKIN)
    # Front white hair bangs
    bang_pts = [
        (head_cx - 7.0, head_cy - 2.0),
        (head_cx - 5.0, head_cy - 9.5),
        (head_cx + 4.0, head_cy - 9.5),
        (head_cx + 8.5, head_cy - 3.0),
        (head_cx + 3.0, head_cy - 1.5),
        (head_cx - 2.0, head_cy - 3.5),
    ]
    fc.draw_poly(bang_pts, COL_HAIR, encode_normal(0.1, -0.35, 0.92))
    # Crimson eye
    fc.ad.ellipse([head_cx + 3.0, head_cy - 1.5, head_cx + 6.0, head_cy + 1.0], fill=COL_CRIMSON)

    # 9. Front Shoulder Pauldron + Front Arm + Alucard Sword
    fc.draw_sphere(sh_x + 2.0, sh_y + 3.0, 5.2, 4.4, COL_SILVER)
    ef_x, ef_y = rot_pt(sh_x + 2.0, sh_y + 4.0, 15.0, p["arm_f_ang"])
    hf_x, hf_y = rot_pt(ef_x, ef_y, 14.0, p["fore_f_ang"])
    fc.draw_capsule((sh_x + 2.0, sh_y + 4.0), (ef_x, ef_y), 3.4, COL_TUNIC_HI)
    fc.draw_capsule((ef_x, ef_y), (hf_x, hf_y), 3.0, COL_SKIN)

    # Alucard Sword (long thin gothic blade)
    sw_tip_x, sw_tip_y = rot_pt(hf_x, hf_y, p["sword_len"], p["sword_ang"])
    sw_back_x, sw_back_y = rot_pt(hf_x, hf_y, -7.0, p["sword_ang"])
    # Blade ink outline + metallic fill + bevel normal
    fc.ad.line([(hf_x, hf_y), (sw_tip_x, sw_tip_y)], fill=COL_INK, width=5)
    fc.ad.line([(hf_x, hf_y), (sw_tip_x, sw_tip_y)], fill=COL_BLADE, width=3)
    fc.ad.line([(hf_x, hf_y), (sw_tip_x, sw_tip_y)], fill=COL_BLADE_EDGE, width=1)
    fc.nd.line([(hf_x, hf_y), (sw_tip_x, sw_tip_y)], fill=encode_normal(0.35, -0.35, 0.87), width=3)
    # Crossguard + pommel
    cg_a = rot_pt(hf_x, hf_y, 5.5, p["sword_ang"] + 90.0)
    cg_b = rot_pt(hf_x, hf_y, 5.5, p["sword_ang"] - 90.0)
    fc.ad.line([cg_a, cg_b], fill=COL_INK, width=4)
    fc.ad.line([cg_a, cg_b], fill=COL_SILVER_HI, width=2)
    fc.ad.ellipse([sw_back_x - 2.0, sw_back_y - 2.0, sw_back_x + 2.0, sw_back_y + 2.0], fill=COL_CRIMSON)

    # 10. Crimson Slash Arc Ribbon (combat / double jump / ultimate)
    if p["slash_arc"] is not None:
        acx, acy, arx, ary, st_d, en_d, salpha = p["slash_arc"]
        if salpha > 5:
            bbox = [acx - arx, acy - ary, acx + arx, acy + ary]
            fc.ad.arc(bbox, start=st_d, end=en_d, fill=(COL_CRIMSON[0], COL_CRIMSON[1], COL_CRIMSON[2], salpha), width=6)
            bbox_in = [acx - arx + 3, acy - ary + 3, acx + arx - 3, acy + ary - 3]
            fc.ad.arc(bbox_in, start=st_d, end=en_d, fill=(COL_CRIMSON_HI[0], COL_CRIMSON_HI[1], COL_CRIMSON_HI[2], salpha), width=2)

    # 11. Hurt flash tint overlay
    if p["hurt_flash"]:
        alpha_mask = fc.albedo.split()[3]
        flash_layer = Image.new("RGBA", (FRAME_W, FRAME_H), (255, 190, 180, 120))
        flash_layer.putalpha(alpha_mask.point(lambda a: int(a * 0.45)))
        fc.albedo = Image.alpha_composite(fc.albedo, flash_layer)

    # Ensure transparent pixels in normal map are flat {128, 128, 255, 255}
    a_px = fc.albedo.load()
    n_px = fc.normal.load()
    for y in range(FRAME_H):
        for x in range(FRAME_W):
            if a_px[x, y][3] == 0:
                n_px[x, y] = (128, 128, 255, 255)

    # Compute exact sockets & hurt_regions for this frame
    sockets = {
        "hand_r": [round(clamp(hf_x, 0.0, FRAME_W - 1.0), 2), round(clamp(hf_y, 0.0, FRAME_H - 1.0), 2)],
        "sword_tip": [round(clamp(sw_tip_x, 0.0, FRAME_W - 1.0), 2), round(clamp(sw_tip_y, 0.0, FRAME_H - 1.0), 2)],
        "aura_core": [round(clamp((hx + sh_x) * 0.5, 0.0, FRAME_W - 1.0), 2), round(clamp((hy + sh_y) * 0.5, 0.0, FRAME_H - 1.0), 2)],
        "head": [round(clamp(head_cx, 0.0, FRAME_W - 1.0), 2), round(clamp(head_cy, 0.0, FRAME_H - 1.0), 2)],
    }

    def clamp_rect(rx, ry, rw, rh):
        x0 = int(clamp(round(rx), 0, FRAME_W - 2))
        y0 = int(clamp(round(ry), 0, FRAME_H - 2))
        x1 = int(clamp(round(rx + rw), x0 + 2, FRAME_W))
        y1 = int(clamp(round(ry + rh), y0 + 2, FRAME_H))
        return [x0, y0, x1 - x0, y1 - y0]

    hurt_regions = [
        {"id": "head", "rect": clamp_rect(head_cx - 9, head_cy - 10, 18, 20), "weak_point": True},
        {"id": "torso", "rect": clamp_rect(min(hx, sh_x) - 10, sh_y - 2, 22, abs(hy - sh_y) + 6), "weak_point": False},
        {"id": "legs", "rect": clamp_rect(hx - 14, hy, 28, max(8, int(max(foot_fy, foot_by) - hy))), "weak_point": False},
    ]

    return fc.albedo, fc.normal, sockets, hurt_regions


def generate_sheet(clips, atlas_rel_path, albedo_out, normal_out, assets_dir):
    cols = FRAMES_PER_CLIP
    rows = len(clips)
    atlas_w = cols * FRAME_W
    atlas_h = rows * FRAME_H
    assert atlas_w <= 2048 and atlas_h <= 2048, f"Atlas {atlas_w}x{atlas_h} exceeds 2048x2048"

    sheet_albedo = Image.new("RGBA", (atlas_w, atlas_h), (0, 0, 0, 0))
    sheet_normal = Image.new("RGBA", (atlas_w, atlas_h), (128, 128, 255, 255))

    for row_idx, (movement, loop_mode, dur_ticks, ev_map) in enumerate(clips):
        frames_json = []
        unique_frames = set()
        for col_idx in range(FRAMES_PER_CLIP):
            albedo_f, normal_f, sockets, hurt_regions = render_alaric_frame(movement, col_idx)
            unique_frames.add(albedo_f.tobytes())
            px = col_idx * FRAME_W
            py = row_idx * FRAME_H
            sheet_albedo.paste(albedo_f, (px, py))
            sheet_normal.paste(normal_f, (px, py))

            ev_list = [{"name": name} for name in ev_map.get(col_idx, [])]
            frames_json.append({
                "rect": [px, py, FRAME_W, FRAME_H],
                "duration_ticks": dur_ticks,
                "canvas": [FRAME_W, FRAME_H],
                "events": ev_list,
                "sockets": sockets,
                "hurt_regions": hurt_regions,
            })

        clip_obj = {
            "version": 1,
            "clip": f"alaric_{movement}",
            "subject": "alaric",
            "movement": movement,
            "control": "canonical_alaric_v1",
            "atlas": atlas_rel_path,
            "atlas_size": [atlas_w, atlas_h],
            "canvas": [FRAME_W, FRAME_H],
            "pivot": PIVOT,
            "loop": loop_mode,
            "frames": frames_json,
        }
        assert len(unique_frames) == FRAMES_PER_CLIP, f"{movement} has duplicate frames ({len(unique_frames)}/12)"
        sidecar_path = assets_dir / f"alaric_{movement}.json"
        with open(sidecar_path, "w", encoding="utf-8") as f:
            json.dump(clip_obj, f, indent=2)
            f.write("\n")

    sheet_albedo.save(albedo_out, "PNG", optimize=True)
    sheet_normal.save(normal_out, "PNG", optimize=True)
    print(f"Generated {albedo_out.name} ({atlas_w}x{atlas_h}) + {normal_out.name} + {len(clips)} sidecars")


def main():
    repo_root = Path(__file__).resolve().parents[3]
    assets_dir = repo_root / "games" / "blood_song" / "assets"
    assets_dir.mkdir(parents=True, exist_ok=True)

    generate_sheet(
        LOCOMOTION_CLIPS,
        "games/blood_song/assets/alaric_locomotion.png",
        assets_dir / "alaric_locomotion.png",
        assets_dir / "alaric_locomotion_normal.png",
        assets_dir,
    )
    generate_sheet(
        COMBAT_CLIPS,
        "games/blood_song/assets/alaric_combat.png",
        assets_dir / "alaric_combat.png",
        assets_dir / "alaric_combat_normal.png",
        assets_dir,
    )


if __name__ == "__main__":
    main()
