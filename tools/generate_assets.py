#!/usr/bin/env python3
"""
VICTOR EXTREME - High-Detail Procedural 3D Mesh, PBR Texture, Font Atlas & Icon Generator
Generates binary .vxmesh and .vxtex assets for the shared C++20 / OpenGL ES 3.2 engine,
plus Play Store / Android adaptive launcher icons and splash screen artwork.
"""

import math
import os
import struct
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS_DIR = ROOT / "assets"
MESH_DIR = ASSETS_DIR / "meshes"
TEX_DIR = ASSETS_DIR / "textures"
ANDROID_RES = ROOT / "android" / "app" / "src" / "main" / "res"
PREVIEW_DIR = ROOT / "tools" / "_preview"
BRANDING_DIR = ROOT / "tools" / "branding"

for d in (MESH_DIR, TEX_DIR, PREVIEW_DIR):
    d.mkdir(parents=True, exist_ok=True)


# ---------------------------------------------------------------------------
# Binary Writers (.vxtex with RGBA pixel-run RLE, .vxmesh multi-material)
# ---------------------------------------------------------------------------

def rle_encode_rgba(pixels: np.ndarray) -> bytes:
    """Lossless 4-byte RGBA PackBits-style RLE encoding."""
    h, w, c = pixels.shape
    assert c == 4
    flat = pixels.reshape(-1, 4)
    arr = flat.view(np.uint32).reshape(-1)
    n = len(arr)
    out = bytearray()
    i = 0
    while i < n:
        val = arr[i]
        run = 1
        while i + run < n and run < 128 and arr[i + run] == val:
            run += 1
        if run >= 2:
            out.append(run - 1)
            out.extend(flat[i].tobytes())
            i += run
        else:
            lit_start = i
            lit_len = 0
            while i + lit_len < n and lit_len < 128:
                if i + lit_len + 1 < n and arr[i + lit_len] == arr[i + lit_len + 1]:
                    if lit_len > 0:
                        break
                lit_len += 1
                if i + lit_len + 1 < n and arr[i + lit_len] == arr[i + lit_len + 1]:
                    break
            out.append(127 + lit_len)
            out.extend(flat[lit_start:lit_start + lit_len].tobytes())
            i += lit_len
    return bytes(out)


def write_vxtex(name: str, img: Image.Image, srgb: bool = True, repeat: bool = True, mipmap: bool = True):
    rgba = np.array(img.convert("RGBA"), dtype=np.uint8)
    h, w, _ = rgba.shape
    flags = (1 if srgb else 0) | (2 if repeat else 0) | (4 if mipmap else 0)
    comp = rle_encode_rgba(rgba)
    path = TEX_DIR / f"{name}.vxtex"
    with open(path, "wb") as f:
        f.write(b"VXTX")
        f.write(struct.pack("<IIIII", 1, w, h, flags, len(comp)))
        f.write(comp)
    return path


class MeshBuilder:
    """Multi-submesh 3D geometry builder with smooth/flat normals and vertex AO."""

    def __init__(self):
        self.submeshes = []

    def add_submesh(
        self,
        name: str,
        base_color=(0.8, 0.8, 0.8, 1.0),
        metallic: float = 0.0,
        roughness: float = 0.5,
        clearcoat: float = 0.0,
        emissive=(0.0, 0.0, 0.0),
        tex_name: str = "",
        double_sided: bool = False,
        alpha_cutout: bool = False,
    ):
        sm = {
            "name": name,
            "base_color": tuple(base_color),
            "metallic": float(metallic),
            "roughness": float(roughness),
            "clearcoat": float(clearcoat),
            "emissive": tuple(emissive),
            "tex_name": tex_name,
            "flags": (1 if double_sided else 0) | (2 if alpha_cutout else 0),
            "verts": [],   # list of [px,py,pz, nx,ny,nz, u,v, ao]
            "indices": [],
        }
        self.submeshes.append(sm)
        return len(self.submeshes) - 1

    def add_vertex(self, sm_idx: int, pos, norm=(0, 1, 0), uv=(0, 0), ao: float = 1.0) -> int:
        sm = self.submeshes[sm_idx]
        idx = len(sm["verts"])
        sm["verts"].append([
            float(pos[0]), float(pos[1]), float(pos[2]),
            float(norm[0]), float(norm[1]), float(norm[2]),
            float(uv[0]), float(uv[1]), float(ao),
        ])
        return idx

    def add_tri(self, sm_idx: int, a: int, b: int, c: int):
        sm = self.submeshes[sm_idx]
        sm["indices"].extend([a, b, c])

    def add_quad(self, sm_idx: int, a: int, b: int, c: int, d: int):
        self.add_tri(sm_idx, a, b, c)
        self.add_tri(sm_idx, a, c, d)

    def add_box(self, sm_idx: int, center, size, rot_x=0.0, rot_y=0.0, rot_z=0.0, uv_scale=(1.0, 1.0), ao_bot=0.65, ao_top=1.0):
        hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
        cx, cy, cz = center
        faces = [
            ((0, 0, 1),  [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)], (uv_scale[0], uv_scale[1])),
            ((0, 0, -1), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)], (uv_scale[0], uv_scale[1])),
            ((1, 0, 0),  [(hx, -hy, hz), (hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz)], (uv_scale[0], uv_scale[1])),
            ((-1, 0, 0), [(-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz)], (uv_scale[0], uv_scale[1])),
            ((0, 1, 0),  [(-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz), (-hx, hy, -hz)], (uv_scale[0], uv_scale[1])),
            ((0, -1, 0), [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)], (uv_scale[0], uv_scale[1])),
        ]
        uvs = [(0, 1), (1, 1), (1, 0), (0, 0)]
        for n, pts, uvs_mul in faces:
            rn = _rot_xyz(n, rot_x, rot_y, rot_z)
            idxs = []
            for k, p in enumerate(pts):
                rp = _rot_xyz(p, rot_x, rot_y, rot_z)
                ao = ao_top if p[1] > 0 else ao_bot
                idxs.append(self.add_vertex(sm_idx, (rp[0] + cx, rp[1] + cy, rp[2] + cz), rn, (uvs[k][0] * uvs_mul[0], uvs[k][1] * uvs_mul[1]), ao))
            self.add_quad(sm_idx, idxs[0], idxs[1], idxs[2], idxs[3])

    def add_cylinder(self, sm_idx: int, p0, p1, r0: float, r1: float, segs: int = 16, cap0=True, cap1=True, ao0=0.85, ao1=1.0):
        p0 = np.array(p0, dtype=np.float64)
        p1 = np.array(p1, dtype=np.float64)
        axis = p1 - p0
        length = np.linalg.norm(axis)
        if length < 1e-6:
            return
        up = axis / length
        ref = np.array([1.0, 0.0, 0.0]) if abs(up[0]) < 0.8 else np.array([0.0, 0.0, 1.0])
        u = np.cross(up, ref)
        u /= np.linalg.norm(u)
        v = np.cross(up, u)

        ring0 = []
        ring1 = []
        for i in range(segs + 1):
            ang = 2.0 * math.pi * i / segs
            ca, sa = math.cos(ang), math.sin(ang)
            radial = u * ca + v * sa
            pt0 = p0 + radial * r0
            pt1 = p1 + radial * r1
            # Slight conical slope correction for normal
            slope = (r0 - r1) / length
            n = radial + up * slope
            n /= np.linalg.norm(n)
            ring0.append(self.add_vertex(sm_idx, pt0, n, (i / segs, 0.0), ao0))
            ring1.append(self.add_vertex(sm_idx, pt1, n, (i / segs, 1.0), ao1))

        for i in range(segs):
            self.add_quad(sm_idx, ring0[i], ring0[i + 1], ring1[i + 1], ring1[i])

        if cap0 and r0 > 1e-5:
            c0 = self.add_vertex(sm_idx, p0, -up, (0.5, 0.5), ao0)
            pts = [self.add_vertex(sm_idx, p0 + (u * math.cos(2 * math.pi * i / segs) + v * math.sin(2 * math.pi * i / segs)) * r0, -up, (0.5, 0.5), ao0) for i in range(segs + 1)]
            for i in range(segs):
                self.add_tri(sm_idx, c0, pts[i + 1], pts[i])
        if cap1 and r1 > 1e-5:
            c1 = self.add_vertex(sm_idx, p1, up, (0.5, 0.5), ao1)
            pts = [self.add_vertex(sm_idx, p1 + (u * math.cos(2 * math.pi * i / segs) + v * math.sin(2 * math.pi * i / segs)) * r1, up, (0.5, 0.5), ao1) for i in range(segs + 1)]
            for i in range(segs):
                self.add_tri(sm_idx, c1, pts[i], pts[i + 1])

    def add_sphere(self, sm_idx: int, center, radius, rings=12, segs=18, scale=(1, 1, 1), ao=1.0):
        cx, cy, cz = center
        grid = []
        for r in range(rings + 1):
            phi = math.pi * r / rings
            sp, cp = math.sin(phi), math.cos(phi)
            row = []
            for s in range(segs + 1):
                theta = 2.0 * math.pi * s / segs
                st, ct = math.sin(theta), math.cos(theta)
                nx = sp * ct
                ny = cp
                nz = sp * st
                px = cx + nx * radius * scale[0]
                py = cy + ny * radius * scale[1]
                pz = cz + nz * radius * scale[2]
                nn = np.array([nx / scale[0], ny / scale[1], nz / scale[2]])
                nn /= max(1e-6, np.linalg.norm(nn))
                row.append(self.add_vertex(sm_idx, (px, py, pz), nn, (s / segs, r / rings), ao))
            grid.append(row)
        for r in range(rings):
            for s in range(segs):
                self.add_quad(sm_idx, grid[r][s], grid[r + 1][s], grid[r + 1][s + 1], grid[r][s + 1])

    def add_loft(self, sm_idx: int, rings_xyz, smooth_v=True, close_u=True):
        """
        Loft a sequence of rings (each ring is a list of 3D points with equal length).
        Computes clean area-weighted smooth normals automatically.
        """
        num_r = len(rings_xyz)
        num_p = len(rings_xyz[0])
        pts = np.array(rings_xyz, dtype=np.float64)  # (R, P, 3)

        # Build quads and compute vertex normals by accumulating face normals
        norms = np.zeros_like(pts)
        for r in range(num_r - 1):
            p_end = num_p if close_u else num_p - 1
            for p in range(p_end):
                p_next = (p + 1) % num_p
                a = pts[r, p]
                b = pts[r, p_next]
                c = pts[r + 1, p_next]
                d = pts[r + 1, p]
                fn = np.cross(b - a, c - a) + np.cross(c - a, d - a)
                norms[r, p] += fn
                norms[r, p_next] += fn
                norms[r + 1, p_next] += fn
                norms[r + 1, p] += fn

        lens = np.linalg.norm(norms, axis=2, keepdims=True)
        norms = np.where(lens > 1e-8, norms / np.maximum(lens, 1e-8), np.array([0, 1, 0]))

        min_y = float(np.min(pts[:, :, 1]))
        max_y = max(min_y + 0.01, float(np.max(pts[:, :, 1])))

        grid_idx = []
        for r in range(num_r):
            row = []
            v_coord = r / max(1, num_r - 1)
            for p in range(num_p):
                u_coord = p / max(1, num_p - 1)
                y_norm = (pts[r, p, 1] - min_y) / (max_y - min_y)
                ao = 0.58 + 0.42 * y_norm
                row.append(self.add_vertex(sm_idx, pts[r, p], norms[r, p], (u_coord, v_coord), ao))
            grid_idx.append(row)

        for r in range(num_r - 1):
            p_end = num_p if close_u else num_p - 1
            for p in range(p_end):
                p_next = (p + 1) % num_p
                self.add_quad(sm_idx, grid_idx[r][p], grid_idx[r][p_next], grid_idx[r + 1][p_next], grid_idx[r + 1][p])

        # Cap ends cleanly if closed loop
        if close_u:
            c0_pt = np.mean(pts[0], axis=0)
            c0_n = np.cross(pts[0, 1] - pts[0, 0], pts[0, 2] - pts[0, 0])
            # Face away from station 1
            dir0 = pts[0, 0] - pts[1, 0]
            if np.dot(c0_n, dir0) < 0:
                c0_n = -c0_n
            c0_n /= max(1e-6, np.linalg.norm(c0_n))
            c0 = self.add_vertex(sm_idx, c0_pt, c0_n, (0.5, 0.0), 0.75)
            cap0 = [self.add_vertex(sm_idx, pts[0, p], c0_n, (0.5, 0.0), 0.75) for p in range(num_p)]
            for p in range(num_p):
                pn = (p + 1) % num_p
                self.add_tri(sm_idx, c0, cap0[pn], cap0[p])

            c1_pt = np.mean(pts[-1], axis=0)
            c1_n = -c0_n
            dir1 = pts[-1, 0] - pts[-2, 0]
            if np.dot(c1_n, dir1) < 0:
                c1_n = -c1_n
            c1_n /= max(1e-6, np.linalg.norm(c1_n))
            c1 = self.add_vertex(sm_idx, c1_pt, c1_n, (0.5, 1.0), 0.75)
            cap1 = [self.add_vertex(sm_idx, pts[-1, p], c1_n, (0.5, 1.0), 0.75) for p in range(num_p)]
            for p in range(num_p):
                pn = (p + 1) % num_p
                self.add_tri(sm_idx, c1, cap1[p], cap1[pn])

    def write(self, name: str):
        path = MESH_DIR / f"{name}.vxmesh"
        bmin = np.array([1e9, 1e9, 1e9], dtype=np.float32)
        bmax = np.array([-1e9, -1e9, -1e9], dtype=np.float32)
        for sm in self.submeshes:
            if sm["verts"]:
                v = np.array(sm["verts"], dtype=np.float32)[:, :3]
                bmin = np.minimum(bmin, v.min(axis=0))
                bmax = np.maximum(bmax, v.max(axis=0))

        with open(path, "wb") as f:
            f.write(b"VXMS")
            f.write(struct.pack("<II", 1, len(self.submeshes)))
            f.write(struct.pack("<6f", *bmin, *bmax))
            for sm in self.submeshes:
                tex_b = sm["tex_name"].encode("utf-8")
                f.write(struct.pack(
                    "<4ffff3fIII",
                    *sm["base_color"],
                    sm["metallic"],
                    sm["roughness"],
                    sm["clearcoat"],
                    *sm["emissive"],
                    sm["flags"],
                    len(tex_b),
                    len(sm["verts"]),
                ))
                f.write(struct.pack("<I", len(sm["indices"])))
                if tex_b:
                    f.write(tex_b)
                if sm["verts"]:
                    v_arr = np.array(sm["verts"], dtype=np.float32)
                    f.write(v_arr.tobytes())
                if sm["indices"]:
                    i_arr = np.array(sm["indices"], dtype=np.uint32)
                    f.write(i_arr.tobytes())
        tri_total = sum(len(s["indices"]) // 3 for s in self.submeshes)
        print(f"  mesh {name}.vxmesh: {len(self.submeshes)} submeshes, {tri_total} tris")
        return path


def _rot_xyz(pt, rx, ry, rz):
    x, y, z = pt
    if rx:
        c, s = math.cos(rx), math.sin(rx)
        y, z = y * c - z * s, y * s + z * c
    if ry:
        c, s = math.cos(ry), math.sin(ry)
        x, z = x * c + z * s, -x * s + z * c
    if rz:
        c, s = math.cos(rz), math.sin(rz)
        x, y = x * c - y * s, x * s + y * c
    return (x, y, z)


# ---------------------------------------------------------------------------
# 1. Procedural High-Resolution PBR Textures
# ---------------------------------------------------------------------------

def tileable_noise(w: int, h: int, freq_x: int, freq_y: int, seed: int = 1) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((freq_y, freq_x), dtype=np.float32)
    img = Image.fromarray((grid * 255).astype(np.uint8)).resize((w, h), Image.Resampling.BICUBIC)
    return np.asarray(img, dtype=np.float32) / 255.0


def generate_textures():
    print("Generating PBR textures...")

    # A) Highway Asphalt Albedo (1024x1024) - 4 lanes across U in [0..1]
    W, H = 1024, 1024
    n1 = tileable_noise(W, H, 128, 128, 11)
    n2 = tileable_noise(W, H, 256, 256, 22)
    n3 = tileable_noise(W, H, 32, 8, 33)
    grain = 0.55 * n1 + 0.30 * n2 + 0.15 * n3

    u = np.linspace(0, 1, W, dtype=np.float32)[None, :]
    v = np.linspace(0, 1, H, dtype=np.float32)[:, None]

    # Realistic asphalt base (sRGB 38..62)
    base_val = 42.0 + grain * 24.0
    # Subtle tire-wear polished darker tracks at lane centers (0.125, 0.375, 0.625, 0.875)
    wear = np.zeros((1, W), dtype=np.float32)
    for lc in (0.125, 0.375, 0.625, 0.875):
        wear += np.exp(-((u - lc - 0.036) / 0.018) ** 2)
        wear += np.exp(-((u - lc + 0.036) / 0.018) ** 2)
    wear = np.clip(wear, 0.0, 1.0)
    base_val = base_val * (1.0 - 0.22 * wear)

    r = base_val * 0.96
    g = base_val * 0.98
    b = base_val * 1.04

    # White dashed lane dividers at u=0.25, 0.50, 0.75 (2 dashes per tile)
    dash = ((v * 2.0) % 1.0) < 0.45
    for ld in (0.25, 0.50, 0.75):
        mask = (np.abs(u - ld) < 0.0065) & dash
        r = np.where(mask, 228.0 - grain * 18.0, r)
        g = np.where(mask, 229.0 - grain * 18.0, g)
        b = np.where(mask, 232.0 - grain * 18.0, b)

    # Outer edge lines: warm yellow/amber on left edge, crisp white on right edge
    left_edge = np.abs(u - 0.022) < 0.008
    right_edge = np.abs(u - 0.978) < 0.008
    r = np.where(left_edge, 224.0, r)
    g = np.where(left_edge, 178.0, g)
    b = np.where(left_edge, 48.0, b)
    r = np.where(right_edge, 225.0, r)
    g = np.where(right_edge, 227.0, g)
    b = np.where(right_edge, 230.0, b)

    asphalt_rgb = np.stack([r, g, b, np.full_like(r, 255.0)], axis=-1).clip(0, 255).astype(np.uint8)
    asphalt_img = Image.fromarray(asphalt_rgb, "RGBA")
    write_vxtex("asphalt_albedo", asphalt_img, srgb=True, repeat=True)
    asphalt_img.save(PREVIEW_DIR / "asphalt_albedo.png")

    # Asphalt Normal + Roughness (R=nx, G=ny, B=nz, A=roughness)
    gx = np.gradient(grain, axis=1) * 2.6
    gy = np.gradient(grain, axis=0) * 2.6
    nz = np.ones_like(gx)
    inv_l = 1.0 / np.sqrt(gx * gx + gy * gy + nz * nz)
    nx_u = ((-gx * inv_l) * 0.5 + 0.5) * 255.0
    ny_u = ((-gy * inv_l) * 0.5 + 0.5) * 255.0
    nz_u = ((nz * inv_l) * 0.5 + 0.5) * 255.0
    rough = (0.76 - 0.34 * wear + (grain - 0.5) * 0.14).clip(0.28, 0.94) * 255.0
    norm_rgba = np.stack([nx_u, ny_u, nz_u, rough], axis=-1).clip(0, 255).astype(np.uint8)
    write_vxtex("asphalt_norm_rough", Image.fromarray(norm_rgba, "RGBA"), srgb=False, repeat=True)

    # B) Building Skyscraper Curtain-Wall Facade (1024x1024 architectural glass & warm office bays)
    rng = np.random.default_rng(77)
    bld = Image.new("RGBA", (1024, 1024), (36, 44, 58, 255))
    draw = ImageDraw.Draw(bld)
    cols, rows = 12, 24
    cw, rh = 1024 // cols, 1024 // rows
    for row in range(rows):
        floor_lit = rng.random()
        # Horizontal spandrel beam between floors
        draw.rectangle([0, row * rh, 1024, row * rh + 6], fill=(54, 62, 76, 255))
        for col in range(cols):
            x0, y0 = col * cw + 4, row * rh + 8
            x1, y1 = (col + 1) * cw - 4, (row + 1) * rh - 3
            lit = rng.random()
            if lit < (0.18 + 0.14 * floor_lit):
                win_col = (242, 198, 128, 255) if rng.random() < 0.7 else (168, 218, 245, 255)
            else:
                # Subtle sky-tinted architectural curtain glass
                shade = int(46 + (row / rows) * 28 + rng.integers(0, 14))
                win_col = (shade, int(shade * 1.16), int(shade * 1.42), 255)
            draw.rectangle([x0, y0, x1, y1], fill=win_col)
            # Subtle vertical mullion
            draw.line([x0 + (x1 - x0) // 2, y0, x0 + (x1 - x0) // 2, y1], fill=(32, 38, 48, 255), width=2)
    # Subtle warm/cyan retail podium trim at ground level
    draw.rectangle([0, 960, 1024, 976], fill=(48, 195, 245, 255))
    draw.rectangle([0, 994, 1024, 1006], fill=(245, 165, 65, 255))
    write_vxtex("building_facade", bld, srgb=True, repeat=True)
    bld.save(PREVIEW_DIR / "building_facade.png")

    # C) Coastal Boardwalk Shops (512x512)
    shop = Image.new("RGBA", (512, 512), (218, 178, 146, 255))
    sd = ImageDraw.Draw(shop)
    # Upper pastel facade + warm lit storefront bays
    for i in range(4):
        bx = i * 128
        wall_cols = [(232, 186, 152, 255), (214, 198, 175, 255), (186, 212, 218, 255), (236, 168, 138, 255)]
        sd.rectangle([bx, 0, bx + 127, 512], fill=wall_cols[i])
        sd.rectangle([bx + 12, 32, bx + 116, 150], fill=(75, 95, 115, 255))
        sd.rectangle([bx + 12, 240, bx + 116, 470], fill=(246, 206, 136, 255))
        # Striped awning
        for s in range(0, 128, 16):
            ac = (205, 58, 52, 255) if (s // 16) % 2 == 0 else (242, 238, 230, 255)
            sd.rectangle([bx + s, 210, bx + s + 15, 242], fill=ac)
    write_vxtex("boardwalk_shop", shop, srgb=True, repeat=True)

    # D) Palm Frond Leaf Texture (512x512 with crisp alpha cutout)
    frond = Image.new("RGBA", (512, 512), (0, 0, 0, 0))
    fd = ImageDraw.Draw(frond)
    # Central stem spine along V (bottom to top)
    fd.line([(256, 510), (256, 12)], fill=(96, 118, 44, 255), width=10)
    for k in range(28):
        t = k / 27.0
        y = int(492 - t * 465)
        span = int(235 * math.sin(math.pi * (0.12 + 0.85 * t)) ** 0.72)
        droop = int(34 + 38 * t)
        g_base = int(105 + 32 * math.sin(t * math.pi))
        col_l = (56, g_base, 36, 255)
        col_r = (66, g_base + 10, 40, 255)
        # Left leaflet blade
        fd.polygon([(256, y), (256 - span, y - droop), (256 - span + 18, y - droop + 14), (256, y + 12)], fill=col_l)
        # Right leaflet blade
        fd.polygon([(256, y), (256 + span, y - droop), (256 + span - 18, y - droop + 14), (256, y + 12)], fill=col_r)
    write_vxtex("palm_frond", frond, srgb=True, repeat=False)
    frond.save(PREVIEW_DIR / "palm_frond.png")

    # E) Golden Sand Beach (512x512)
    sn1 = tileable_noise(512, 512, 64, 64, 91)
    sn2 = tileable_noise(512, 512, 16, 128, 92)
    sv = np.linspace(0, 2 * math.pi * 6, 512, dtype=np.float32)[:, None]
    ripple = 0.5 + 0.5 * np.sin(sv + sn2 * 3.2)
    sr = (214 + (sn1 - 0.5) * 26 + ripple * 12).clip(0, 255)
    sg = (186 + (sn1 - 0.5) * 24 + ripple * 10).clip(0, 255)
    sb = (138 + (sn1 - 0.5) * 20 + ripple * 6).clip(0, 255)
    sand_rgba = np.stack([sr, sg, sb, np.full_like(sr, 255.0)], axis=-1).astype(np.uint8)
    write_vxtex("sand_beach", Image.fromarray(sand_rgba, "RGBA"), srgb=True, repeat=True)

    # F) Ocean Wave Normal Map (512x512)
    wn1 = tileable_noise(512, 512, 32, 32, 101)
    wn2 = tileable_noise(512, 512, 96, 64, 102)
    wh = 0.65 * wn1 + 0.35 * wn2
    wgx = np.gradient(wh, axis=1) * 4.5
    wgy = np.gradient(wh, axis=0) * 4.5
    wnz = np.ones_like(wgx)
    wl = 1.0 / np.sqrt(wgx * wgx + wgy * wgy + wnz * wnz)
    wn_rgba = np.stack([
        ((-wgx * wl) * 0.5 + 0.5) * 255.0,
        ((-wgy * wl) * 0.5 + 0.5) * 255.0,
        ((wnz * wl) * 0.5 + 0.5) * 255.0,
        (wh * 255.0),
    ], axis=-1).clip(0, 255).astype(np.uint8)
    write_vxtex("water_normal", Image.fromarray(wn_rgba, "RGBA"), srgb=False, repeat=True)

    # G) Crate Texture (512x512)
    crate = Image.new("RGBA", (512, 512), (206, 152, 72, 255))
    cd = ImageDraw.Draw(crate)
    cd.rectangle([0, 0, 511, 511], outline=(58, 62, 68, 255), width=26)
    for k in range(8):
        y = 54 + k * 54
        cd.line([(26, y), (485, y)], fill=(156, 108, 46, 255), width=8)
    cd.line([(26, 26), (485, 485)], fill=(70, 74, 80, 255), width=18)
    cd.line([(485, 26), (26, 485)], fill=(70, 74, 80, 255), width=18)
    write_vxtex("crate_albedo", crate, srgb=True, repeat=False)

    # H) License Plate "RACE777" (256x128)
    plate = Image.new("RGBA", (256, 128), (234, 236, 240, 255))
    pd = ImageDraw.Draw(plate)
    pd.rectangle([0, 0, 255, 127], outline=(24, 28, 34, 255), width=6)
    pd.rectangle([6, 6, 36, 121], fill=(22, 68, 165, 255))
    try:
        pf = ImageFont.truetype("C:/Windows/Fonts/bahnschrift.ttf", 52)
    except Exception:
        pf = ImageFont.load_default()
    pd.text((48, 34), "RACE777", fill=(20, 24, 30, 255), font=pf)
    write_vxtex("plate_race777", plate, srgb=True, repeat=False)


def generate_font_and_ui_atlas():
    print("Generating Font Atlas & UI Icon Atlas...")
    # Font Atlas: 1024x1024, 10x10 grid of cells (100px each) for ASCII 32..126
    AW, AH = 1024, 1024
    CELL = 100
    atlas = Image.new("RGBA", (AW, AH), (255, 255, 255, 0))
    draw = ImageDraw.Draw(atlas)
    try:
        font = ImageFont.truetype("C:/Windows/Fonts/bahnschrift.ttf", 68)
    except Exception:
        font = ImageFont.truetype("C:/Windows/Fonts/segoeuib.ttf", 64)

    metrics = []
    for idx in range(95):
        ch = chr(32 + idx)
        col = idx % 10
        row = idx // 10
        cx = col * CELL
        cy = row * CELL
        bbox = draw.textbbox((0, 0), ch, font=font)
        adv = float(draw.textlength(ch, font=font))
        gw = max(1, bbox[2] - bbox[0])
        gh = max(1, bbox[3] - bbox[1])
        # Draw white glyph onto transparent background
        ox = cx + 10 - bbox[0]
        oy = cy + 12 - bbox[1]
        draw.text((ox, oy), ch, font=font, fill=(255, 255, 255, 255))
        u0 = (cx + 8) / AW
        v0 = (cy + 10) / AH
        u1 = (cx + 12 + gw) / AW
        v1 = (cy + 14 + gh) / AH
        metrics.append((u0, v0, u1, v1, adv / 68.0, (gw + 4) / 68.0, (gh + 4) / 68.0, (bbox[1]) / 68.0))

    write_vxtex("font_atlas", atlas, srgb=True, repeat=False, mipmap=False)
    with open(TEX_DIR / "font_metrics.bin", "wb") as mf:
        mf.write(struct.pack("<II", 1, len(metrics)))
        for m in metrics:
            mf.write(struct.pack("<8f", *m))

    # UI Icons Atlas: 1024x512 -> 8x4 grid of 128x128 icons
    IW, IH = 1024, 512
    icons = Image.new("RGBA", (IW, IH), (0, 0, 0, 0))
    idraw = ImageDraw.Draw(icons)

    def cell_xy(idx):
        return (idx % 8) * 128, (idx // 8) * 128

    # 0: Pause ||
    x, y = cell_xy(0)
    idraw.rounded_rectangle([x + 34, y + 26, x + 54, y + 102], radius=6, fill=(255, 255, 255, 255))
    idraw.rounded_rectangle([x + 74, y + 26, x + 94, y + 102], radius=6, fill=(255, 255, 255, 255))

    # 1: Left Chevron <
    x, y = cell_xy(1)
    idraw.polygon([(x + 82, y + 24), (x + 36, y + 64), (x + 82, y + 104), (x + 96, y + 90), (x + 64, y + 64), (x + 96, y + 38)], fill=(255, 255, 255, 255))

    # 2: Right Chevron >
    x, y = cell_xy(2)
    idraw.polygon([(x + 46, y + 24), (x + 92, y + 64), (x + 46, y + 104), (x + 32, y + 90), (x + 64, y + 64), (x + 32, y + 38)], fill=(255, 255, 255, 255))

    # 3: Rocket / Missile Icon
    x, y = cell_xy(3)
    idraw.polygon([(x + 96, y + 28), (x + 62, y + 40), (x + 36, y + 66), (x + 60, y + 90), (x + 86, y + 64)], fill=(255, 255, 255, 255))
    idraw.polygon([(x + 46, y + 54), (x + 26, y + 56), (x + 38, y + 72)], fill=(235, 240, 255, 255))
    idraw.polygon([(x + 74, y + 82), (x + 72, y + 102), (x + 56, y + 88)], fill=(235, 240, 255, 255))
    idraw.polygon([(x + 34, y + 78), (x + 22, y + 104), (x + 48, y + 92)], fill=(255, 165, 45, 255))

    # 4: Nitro N2O Bottle Icon (tilted glowing cyan bottle matching reference HUD)
    x, y = cell_xy(4)
    bottle_img = Image.new("RGBA", (128, 128), (0, 0, 0, 0))
    bd = ImageDraw.Draw(bottle_img)
    bd.rounded_rectangle([42, 34, 86, 108], radius=16, fill=(24, 186, 255, 255), outline=(225, 248, 255, 255), width=4)
    bd.rectangle([53, 20, 75, 36], fill=(205, 238, 255, 255))
    bd.rounded_rectangle([48, 12, 80, 22], radius=4, fill=(255, 255, 255, 255))
    try:
        bf = ImageFont.truetype("C:/Windows/Fonts/bahnschrift.ttf", 20)
    except Exception:
        bf = ImageFont.load_default()
    bd.text((46, 58), "N2O", fill=(255, 255, 255, 255), font=bf)
    bottle_rot = bottle_img.rotate(26, resample=Image.Resampling.BICUBIC)
    icons.alpha_composite(bottle_rot, (x, y))

    # 5: Gold Star Coin
    x, y = cell_xy(5)
    idraw.ellipse([x + 14, y + 14, x + 114, y + 114], fill=(255, 188, 26, 255), outline=(255, 236, 120, 255), width=6)
    idraw.ellipse([x + 24, y + 24, x + 104, y + 104], outline=(212, 130, 8, 255), width=4)
    star_pts = []
    for k in range(10):
        ang = -math.pi * 0.5 + k * math.pi / 5.0
        rad = 30 if k % 2 == 0 else 13
        star_pts.append((x + 64 + math.cos(ang) * rad, y + 64 + math.sin(ang) * rad))
    idraw.polygon(star_pts, fill=(255, 245, 170, 255))

    # 6: Purple Gem
    x, y = cell_xy(6)
    idraw.polygon([(x + 64, y + 16), (x + 108, y + 48), (x + 92, y + 110), (x + 36, y + 110), (x + 20, y + 48)], fill=(196, 56, 245, 255), outline=(245, 185, 255, 255), width=4)
    idraw.polygon([(x + 64, y + 24), (x + 92, y + 48), (x + 64, y + 98), (x + 36, y + 48)], fill=(232, 120, 255, 255))

    # 7: Heart (Hull HP)
    x, y = cell_xy(7)
    idraw.ellipse([x + 20, y + 26, x + 68, y + 74], fill=(235, 38, 56, 255))
    idraw.ellipse([x + 60, y + 26, x + 108, y + 74], fill=(235, 38, 56, 255))
    idraw.polygon([(x + 22, y + 58), (x + 106, y + 58), (x + 64, y + 108)], fill=(235, 38, 56, 255))

    # 8: Crosshair Target
    x, y = cell_xy(8)
    idraw.ellipse([x + 22, y + 22, x + 106, y + 106], outline=(255, 255, 255, 255), width=6)
    idraw.ellipse([x + 54, y + 54, x + 74, y + 74], outline=(255, 95, 70, 255), width=5)
    for dx, dy in [(-1, 0), (1, 0), (0, -1), (0, 1)]:
        idraw.line([(x + 64 + dx * 16, y + 64 + dy * 16), (x + 64 + dx * 50, y + 64 + dy * 50)], fill=(255, 255, 255, 255), width=6)

    # 9: Brake Pedal
    x, y = cell_xy(9)
    idraw.rounded_rectangle([x + 26, y + 22, x + 102, y + 106], radius=12, fill=(210, 215, 224, 255), outline=(255, 255, 255, 255), width=4)
    for py in range(38, 96, 18):
        for px in range(42, 92, 20):
            idraw.ellipse([x + px - 4, y + py - 4, x + px + 4, y + py + 4], fill=(70, 76, 86, 255))

    # 10: Tilt Phone Icon
    x, y = cell_xy(10)
    idraw.rounded_rectangle([x + 30, y + 40, x + 98, y + 88], radius=10, outline=(255, 255, 255, 255), width=6)
    idraw.arc([x + 12, y + 26, x + 46, y + 100], start=110, end=250, fill=(255, 210, 60, 255), width=6)
    idraw.arc([x + 82, y + 26, x + 116, y + 100], start=-70, end=70, fill=(255, 210, 60, 255), width=6)

    # 11: Trophy
    x, y = cell_xy(11)
    idraw.polygon([(x + 34, y + 24), (x + 94, y + 24), (x + 82, y + 72), (x + 46, y + 72)], fill=(255, 198, 45, 255))
    idraw.rectangle([x + 58, y + 72, x + 70, y + 94], fill=(255, 198, 45, 255))
    idraw.rounded_rectangle([x + 40, y + 92, x + 88, y + 108], radius=4, fill=(235, 165, 25, 255))

    write_vxtex("ui_icons", icons, srgb=True, repeat=False, mipmap=False)
    icons.save(PREVIEW_DIR / "ui_icons.png")


# ---------------------------------------------------------------------------
# 2. High-Detail Sculpted 3D Meshes
# ---------------------------------------------------------------------------

def build_wheel_mesh(name: str, tire_r=0.35, width=0.28, spoke_count=10, rim_col=(0.56, 0.58, 0.62, 1.0), caliper_col=(0.82, 0.12, 0.12, 1.0)):
    mb = MeshBuilder()
    sm_tire = mb.add_submesh("Tire", base_color=(0.08, 0.085, 0.09, 1.0), metallic=0.0, roughness=0.84)
    sm_rim = mb.add_submesh("AlloyRim", base_color=rim_col, metallic=0.92, roughness=0.22)
    sm_brake = mb.add_submesh("BrakeRotor", base_color=(0.35, 0.36, 0.38, 1.0), metallic=0.85, roughness=0.36)
    sm_caliper = mb.add_submesh("Caliper", base_color=caliper_col, metallic=0.2, roughness=0.32)

    segs = 28
    # Tire profile revolved around X axis (wheel axle along X)
    hw = width * 0.5
    rim_r = tire_r * 0.64
    prof = [
        (hw * 0.72, rim_r),
        (hw * 0.98, tire_r * 0.80),
        (hw * 0.95, tire_r * 0.97),
        (hw * 0.72, tire_r),
        (-hw * 0.72, tire_r),
        (-hw * 0.95, tire_r * 0.97),
        (-hw * 0.98, tire_r * 0.80),
        (-hw * 0.72, rim_r),
    ]
    rings = []
    for px, pr in prof:
        ring = []
        for s in range(segs):
            ang = 2.0 * math.pi * s / segs
            ring.append((px, math.sin(ang) * pr, math.cos(ang) * pr))
        rings.append(ring)
    mb.add_loft(sm_tire, rings, close_u=True)

    # Alloy wheel barrel + center hub + spokes
    mb.add_cylinder(sm_rim, (-hw * 0.74, 0, 0), (hw * 0.74, 0, 0), rim_r * 0.98, rim_r * 0.98, segs=24, cap0=False, cap1=False)
    mb.add_cylinder(sm_rim, (-hw * 0.25, 0, 0), (hw * 0.66, 0, 0), rim_r * 0.26, rim_r * 0.22, segs=16)
    for k in range(spoke_count):
        ang = 2.0 * math.pi * k / spoke_count
        cy, cz = math.sin(ang) * rim_r * 0.94, math.cos(ang) * rim_r * 0.94
        mb.add_cylinder(sm_rim, (hw * 0.52, 0, 0), (hw * 0.58, cy, cz), 0.022, 0.016, segs=6)
        mb.add_cylinder(sm_rim, (-hw * 0.52, 0, 0), (-hw * 0.58, cy, cz), 0.022, 0.016, segs=6)

    # Brake rotor & caliper
    mb.add_cylinder(sm_brake, (-hw * 0.25, 0, 0), (hw * 0.25, 0, 0), rim_r * 0.72, rim_r * 0.72, segs=20)
    mb.add_box(sm_caliper, (0, rim_r * 0.55, -rim_r * 0.22), (hw * 0.62, 0.11, 0.14))
    mb.write(name)


def _catmull_rom_sample(stations, num_samples):
    """Smoothly interpolates longitudinal vehicle stations (each a tuple of floats)."""
    n = len(stations)
    cols = len(stations[0])
    out = []
    for k in range(num_samples):
        u = (k / max(1, num_samples - 1)) * (n - 1)
        i1 = min(n - 1, int(math.floor(u)))
        t = u - i1
        i0 = max(0, i1 - 1)
        i2 = min(n - 1, i1 + 1)
        i3 = min(n - 1, i1 + 2)
        t2, t3 = t * t, t * t * t
        row = []
        for c in range(cols):
            p0, p1, p2, p3 = stations[i0][c], stations[i1][c], stations[i2][c], stations[i3][c]
            v = 0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3)
            row.append(v)
        out.append(tuple(row))
    return out


def build_player_supercar():
    mb = MeshBuilder()
    sm_paint = mb.add_submesh("CrimsonPaint", base_color=(0.74, 0.045, 0.055, 1.0), metallic=0.42, roughness=0.14, clearcoat=1.0)
    sm_carbon = mb.add_submesh("CarbonFiber", base_color=(0.075, 0.08, 0.09, 1.0), metallic=0.18, roughness=0.30, clearcoat=0.35)
    sm_glass = mb.add_submesh("TintedGlass", base_color=(0.05, 0.065, 0.095, 1.0), metallic=0.12, roughness=0.05, clearcoat=1.0)
    sm_tail = mb.add_submesh("TaillightLED", base_color=(0.95, 0.12, 0.08, 1.0), metallic=0.0, roughness=0.1, emissive=(3.4, 0.28, 0.12))
    sm_head = mb.add_submesh("HeadlightLED", base_color=(0.95, 0.97, 1.0, 1.0), metallic=0.0, roughness=0.1, emissive=(3.6, 3.4, 2.9))
    sm_exhaust = mb.add_submesh("ExhaustPlasma", base_color=(0.2, 0.7, 1.0, 1.0), metallic=0.1, roughness=0.2, emissive=(0.45, 1.75, 4.4))
    sm_plate = mb.add_submesh("LicensePlate", base_color=(0.92, 0.92, 0.92, 1.0), metallic=0.1, roughness=0.35, tex_name="plate_race777")

    # High-resolution widebody supercar stations along Z (-2.30 front nose -> +2.22 rear fascia)
    # (z, halfW, fenderW, botY, midY, shoulderY, roofY, roofW, hoodArch)
    raw_stations = [
        (-2.30, 0.72, 0.78, 0.17, 0.30, 0.44, 0.46, 0.50, 0.02),
        (-2.12, 0.86, 0.94, 0.15, 0.38, 0.56, 0.59, 0.62, 0.04),
        (-1.68, 0.93, 1.02, 0.15, 0.44, 0.66, 0.69, 0.68, 0.05),  # Front wheel arch
        (-1.22, 0.93, 1.00, 0.15, 0.43, 0.68, 0.72, 0.70, 0.05),
        (-0.82, 0.92, 0.96, 0.15, 0.43, 0.70, 0.80, 0.68, 0.03),  # Cowl base
        (-0.36, 0.92, 0.95, 0.15, 0.44, 0.73, 1.15, 0.61, 0.02),  # Windshield crown
        (0.10,  0.93, 0.96, 0.15, 0.45, 0.76, 1.21, 0.58, 0.02),  # Cabin apex
        (0.65,  0.95, 0.99, 0.15, 0.46, 0.80, 1.16, 0.58, 0.02),  # Fastback slope
        (1.22,  0.97, 1.06, 0.16, 0.48, 0.85, 1.00, 0.62, 0.03),  # Muscular rear haunch
        (1.78,  0.96, 1.05, 0.18, 0.50, 0.87, 0.89, 0.68, 0.03),  # Rear arch
        (2.18,  0.90, 0.93, 0.23, 0.48, 0.83, 0.84, 0.64, 0.01),  # Rear tail fascia
    ]
    stations = _catmull_rom_sample(raw_stations, 28)

    rings = []
    for z, hw, fw, by, my, sy, ry, rw, harch in stations:
        # Subtle wheel-arch recess indentation around front (-1.45) and rear (+1.45) axle zones
        arch_pull = 0.0
        for az in (-1.45, 1.45):
            dz = abs(z - az)
            if dz < 0.40:
                arch_pull = max(arch_pull, 0.11 * math.cos((dz / 0.40) * math.pi * 0.5))
        lw = fw - arch_pull * 0.55
        by_arch = by + arch_pull * 0.30
        my_arch = my + arch_pull * 0.14
        ring = [
            (hw * 0.72, by_arch, z),
            (lw * 0.92, by_arch + 0.08, z),
            (lw,        my_arch, z),
            (lw * 1.01, (my_arch + sy) * 0.52, z),
            (hw * 0.96, sy * 0.95, z),
            (hw * 0.88, sy, z),
            (rw * 1.06, (sy + ry) * 0.54, z),
            (rw,        ry, z),
            (rw * 0.48, ry + harch, z),
            (0.0,       ry + harch * 1.25, z),
            (-rw * 0.48, ry + harch, z),
            (-rw,        ry, z),
            (-rw * 1.06, (sy + ry) * 0.54, z),
            (-hw * 0.88, sy, z),
            (-hw * 0.96, sy * 0.95, z),
            (-lw * 1.01, (my_arch + sy) * 0.52, z),
            (-lw,        my_arch, z),
            (-lw * 0.92, by_arch + 0.08, z),
            (-hw * 0.72, by_arch, z),
        ]
        rings.append(ring)
    mb.add_loft(sm_paint, rings, close_u=True)

    # Dark inner wheel well liners so wheel arches never look hollow or bright red inside
    for az in (-1.45, 1.45):
        for sx in (-0.82, 0.82):
            mb.add_cylinder(sm_carbon, (sx - 0.14, 0.36, az), (sx + 0.14, 0.36, az), 0.39, 0.39, segs=16)

    # Tinted Windshield + Side Greenhouse + Rear Louver Window
    mb.add_loft(sm_glass, [
        [(0.64, 0.72, -0.94), (0.63, 0.75, -0.94), (0.0, 0.77, -0.94), (-0.63, 0.75, -0.94), (-0.64, 0.72, -0.94)],
        [(0.60, 1.07, -0.32), (0.58, 1.22, -0.05), (0.0, 1.24, -0.05), (-0.58, 1.22, -0.05), (-0.60, 1.07, -0.32)],
        [(0.57, 1.16, 0.46),  (0.55, 1.20, 0.46),  (0.0, 1.22, 0.46),  (-0.55, 1.20, 0.46),  (-0.57, 1.16, 0.46)],
        [(0.55, 0.94, 1.25),  (0.54, 0.98, 1.25),  (0.0, 1.00, 1.25),  (-0.54, 0.98, 1.25),  (-0.55, 0.94, 1.25)],
        [(0.58, 0.85, 1.72),  (0.56, 0.88, 1.72),  (0.0, 0.90, 1.72),  (-0.56, 0.88, 1.72),  (-0.58, 0.85, 1.72)],
    ], close_u=True)
    for k in range(5):
        lz = 0.72 + k * 0.20
        ly = 1.12 - k * 0.055
        mb.add_box(sm_carbon, (0, ly, lz), (1.02 - k * 0.02, 0.025, 0.09), rot_x=-0.16)

    # Carbon Front Splitter, Side Skirts & Aggressive Rear Diffuser with Vertical Fins
    mb.add_box(sm_carbon, (0, 0.14, -2.18), (1.92, 0.045, 0.48))
    mb.add_box(sm_carbon, (0.96, 0.16, 0.0), (0.14, 0.07, 2.75))
    mb.add_box(sm_carbon, (-0.96, 0.16, 0.0), (0.14, 0.07, 2.75))
    mb.add_box(sm_carbon, (0, 0.27, 2.08), (1.76, 0.24, 0.34))
    for fx in (-0.56, -0.28, 0.0, 0.28, 0.56):
        mb.add_box(sm_carbon, (fx, 0.22, 2.18), (0.04, 0.22, 0.24))

    # Sculpted Carbon GT Wing Spoiler + Twin Swan-Neck Pylons + Wingtip Endplates
    mb.add_box(sm_carbon, (0, 1.13, 1.96), (1.96, 0.04, 0.30), rot_x=0.08)
    mb.add_box(sm_carbon, (0.98, 1.12, 1.96), (0.03, 0.22, 0.36))
    mb.add_box(sm_carbon, (-0.98, 1.12, 1.96), (0.03, 0.22, 0.36))
    mb.add_box(sm_carbon, (0.48, 0.96, 1.92), (0.045, 0.32, 0.14), rot_x=0.22)
    mb.add_box(sm_carbon, (-0.48, 0.96, 1.92), (0.045, 0.32, 0.14), rot_x=0.22)

    # Side Mirrors
    for sx in (-1.04, 1.04):
        mb.add_box(sm_paint, (sx, 0.78, -0.45), (0.20, 0.09, 0.14), rot_y=0.25 if sx > 0 else -0.25)

    # Dual-C LED Taillights + Center Brake Strip + Front Headlights
    for sx in (-0.64, 0.64):
        mb.add_box(sm_tail, (sx, 0.72, 2.18), (0.48, 0.055, 0.05))
        mb.add_box(sm_tail, (sx, 0.62, 2.18), (0.44, 0.045, 0.05))
        mb.add_box(sm_tail, (sx + (0.20 if sx > 0 else -0.20), 0.67, 2.18), (0.08, 0.14, 0.05))
        mb.add_box(sm_head, (sx, 0.48, -2.23), (0.36, 0.08, 0.08))
    mb.add_box(sm_tail, (0, 0.85, 2.14), (0.46, 0.03, 0.04))

    # Quad Exhaust Tips + Inner Glowing Blue Nitro Plasma Ports
    for ex in (-0.66, -0.46, 0.46, 0.66):
        mb.add_cylinder(sm_carbon, (ex, 0.24, 2.02), (ex, 0.24, 2.26), 0.068, 0.072, segs=12)
        mb.add_cylinder(sm_exhaust, (ex, 0.24, 2.18), (ex, 0.24, 2.265), 0.048, 0.052, segs=12)

    # Rear License Plate "RACE777"
    p0 = mb.add_vertex(sm_plate, (-0.24, 0.38, 2.215), (0, 0, 1), (0, 1))
    p1 = mb.add_vertex(sm_plate, (0.24, 0.38, 2.215), (0, 0, 1), (1, 1))
    p2 = mb.add_vertex(sm_plate, (0.24, 0.56, 2.215), (0, 0, 1), (1, 0))
    p3 = mb.add_vertex(sm_plate, (-0.24, 0.56, 2.215), (0, 0, 1), (0, 0))
    mb.add_quad(sm_plate, p0, p1, p2, p3)

    mb.write("player_body")
    build_wheel_mesh("player_wheel", tire_r=0.36, width=0.34, spoke_count=10)

    # Side-mounted Rotary Cannon / Rocket Pod (left & right mirrorable)
    mg = MeshBuilder()
    sm_gun = mg.add_submesh("GunMetal", base_color=(0.14, 0.15, 0.18, 1.0), metallic=0.88, roughness=0.28)
    sm_muzzle = mg.add_submesh("GunMuzzle", base_color=(1.0, 0.48, 0.12, 1.0), metallic=0.2, roughness=0.2, emissive=(2.5, 0.9, 0.2))
    mg.add_box(sm_gun, (-0.12, 0.0, 0.0), (0.26, 0.10, 0.28))
    mg.add_cylinder(sm_gun, (0.04, 0.0, 0.45), (0.04, 0.0, -0.55), 0.13, 0.12, segs=14)
    for b in range(6):
        ang = 2.0 * math.pi * b / 6.0
        bx = 0.04 + math.cos(ang) * 0.065
        by = math.sin(ang) * 0.065
        mg.add_cylinder(sm_gun, (bx, by, -0.35), (bx, by, -0.82), 0.022, 0.022, segs=8)
    mg.add_cylinder(sm_muzzle, (0.04, 0.0, -0.78), (0.04, 0.0, -0.85), 0.085, 0.075, segs=12)
    mg.write("player_gun")


def build_traffic_vehicles():
    # 1) Sedan / Police Interceptor (smooth 20-station lofted bodywork!)
    for is_police in (False, True):
        mb = MeshBuilder()
        body_col = (0.12, 0.34, 0.86, 1.0) if is_police else (0.85, 0.87, 0.90, 1.0)
        sm_paint = mb.add_submesh("Paint", base_color=body_col, metallic=0.45, roughness=0.18, clearcoat=0.9)
        sm_trim = mb.add_submesh("Trim", base_color=(0.10, 0.11, 0.13, 1.0), metallic=0.2, roughness=0.45)
        sm_glass = mb.add_submesh("Glass", base_color=(0.06, 0.08, 0.11, 1.0), metallic=0.1, roughness=0.06, clearcoat=1.0)
        sm_tail = mb.add_submesh("Tail", base_color=(0.95, 0.14, 0.10, 1.0), metallic=0.0, roughness=0.15, emissive=(2.4, 0.22, 0.10))
        sm_head = mb.add_submesh("Head", base_color=(0.95, 0.97, 1.0, 1.0), metallic=0.0, roughness=0.15, emissive=(2.4, 2.3, 2.0))

        raw_s = [
            (-2.30, 0.78, 0.18, 0.44, 0.56, 0.57, 0.62),
            (-1.90, 0.90, 0.17, 0.52, 0.66, 0.68, 0.72),
            (-1.10, 0.92, 0.16, 0.54, 0.74, 0.78, 0.74),
            (-0.40, 0.92, 0.16, 0.54, 0.78, 1.26, 0.66),
            (0.45,  0.92, 0.16, 0.54, 0.80, 1.30, 0.65),
            (1.25,  0.93, 0.17, 0.54, 0.82, 0.95, 0.70),
            (1.95,  0.91, 0.18, 0.54, 0.84, 0.86, 0.72),
            (2.26,  0.84, 0.22, 0.52, 0.80, 0.81, 0.68),
        ]
        stations = _catmull_rom_sample(raw_s, 20)
        rings = []
        for z, hw, by, my, sy, ry, rw in stations:
            rings.append([
                (hw * 0.80, by, z), (hw, my, z), (hw * 0.94, sy, z),
                (rw, ry, z), (0.0, ry + 0.03, z), (-rw, ry, z),
                (-hw * 0.94, sy, z), (-hw, my, z), (-hw * 0.80, by, z)
            ])
        mb.add_loft(sm_paint, rings, close_u=True)
        for az in (-1.40, 1.40):
            for sx in (-0.78, 0.78):
                mb.add_cylinder(sm_trim, (sx - 0.12, 0.35, az), (sx + 0.12, 0.35, az), 0.37, 0.37, segs=14)
        mb.add_loft(sm_glass, [
            [(0.64, 0.78, -0.92), (0.63, 0.81, -0.92), (-0.63, 0.81, -0.92), (-0.64, 0.78, -0.92)],
            [(0.61, 1.24, -0.30), (0.59, 1.31, -0.10), (-0.59, 1.31, -0.10), (-0.61, 1.24, -0.30)],
            [(0.59, 1.26, 0.45),  (0.57, 1.29, 0.45),  (-0.57, 1.29, 0.45),  (-0.59, 1.26, 0.45)],
            [(0.63, 0.88, 1.38),  (0.61, 0.92, 1.38),  (-0.61, 0.92, 1.38),  (-0.63, 0.88, 1.38)],
        ], close_u=True)
        mb.add_box(sm_trim, (0, 0.20, 0.0), (1.84, 0.10, 4.40))
        for sx in (-0.64, 0.64):
            mb.add_box(sm_tail, (sx, 0.68, 2.26), (0.38, 0.11, 0.06))
            mb.add_box(sm_head, (sx, 0.50, -2.26), (0.34, 0.10, 0.06))

        if is_police:
            mb.add_box(sm_trim, (0, 1.12, 2.08), (1.60, 0.04, 0.22))
            sm_red = mb.add_submesh("SirenRed", base_color=(1.0, 0.12, 0.12, 1.0), metallic=0.0, roughness=0.1, emissive=(3.5, 0.15, 0.15))
            sm_blue = mb.add_submesh("SirenBlue", base_color=(0.12, 0.45, 1.0, 1.0), metallic=0.0, roughness=0.1, emissive=(0.15, 0.75, 4.0))
            mb.add_box(sm_trim, (0, 1.36, 0.10), (1.06, 0.07, 0.24))
            mb.add_box(sm_red, (-0.30, 1.39, 0.10), (0.40, 0.09, 0.20))
            mb.add_box(sm_blue, (0.30, 1.39, 0.10), (0.40, 0.09, 0.20))
            mb.write("police_car")
        else:
            mb.write("sedan_car")

    # 2) Armored Black Tactical SUV
    mb = MeshBuilder()
    sm_paint = mb.add_submesh("ArmorBlack", base_color=(0.11, 0.12, 0.14, 1.0), metallic=0.45, roughness=0.28, clearcoat=0.6)
    sm_trim = mb.add_submesh("Bullbar", base_color=(0.16, 0.17, 0.19, 1.0), metallic=0.7, roughness=0.35)
    sm_glass = mb.add_submesh("Glass", base_color=(0.05, 0.06, 0.08, 1.0), metallic=0.1, roughness=0.08, clearcoat=1.0)
    sm_tail = mb.add_submesh("Tail", base_color=(0.95, 0.15, 0.10, 1.0), metallic=0.0, roughness=0.15, emissive=(2.4, 0.2, 0.1))
    sm_redbar = mb.add_submesh("TacticalBar", base_color=(1.0, 0.18, 0.12, 1.0), metallic=0.0, roughness=0.1, emissive=(2.8, 0.25, 0.1))
    mb.add_loft(sm_paint, [
        [(-0.92, 0.30, -2.42), (0.92, 0.30, -2.42), (0.95, 0.94, -2.35), (0.86, 1.04, -2.28), (-0.86, 1.04, -2.28), (-0.95, 0.94, -2.35)],
        [(-0.98, 0.28, -1.25), (0.98, 0.28, -1.25), (1.02, 1.06, -1.22), (0.90, 1.15, -1.10), (-0.90, 1.15, -1.10), (-1.02, 1.06, -1.22)],
        [(-0.98, 0.28, -0.55), (0.98, 0.28, -0.55), (1.02, 1.12, -0.55), (0.85, 1.76, -0.45), (-0.85, 1.76, -0.45), (-1.02, 1.12, -0.55)],
        [(-0.98, 0.28, 1.95),  (0.98, 0.28, 1.95),  (1.02, 1.12, 1.95),  (0.86, 1.74, 1.85),  (-0.86, 1.74, 1.85),  (-1.02, 1.12, 1.95)],
        [(-0.92, 0.32, 2.38),  (0.92, 0.32, 2.38),  (0.96, 1.05, 2.38),  (0.84, 1.66, 2.25),  (-0.84, 1.66, 2.25),  (-0.96, 1.05, 2.38)],
    ], close_u=True)
    mb.add_box(sm_glass, (0, 1.40, 0.72), (1.76, 0.44, 2.55))
    mb.add_box(sm_trim, (0, 0.65, -2.48), (1.65, 0.48, 0.16))
    mb.add_box(sm_redbar, (0, 1.80, 0.20), (1.12, 0.10, 0.22))
    for sx in (-0.72, 0.72):
        mb.add_box(sm_tail, (sx, 0.92, 2.39), (0.28, 0.26, 0.06))
    mb.write("armored_suv")

    # 3) Cargo Box Truck (detailed cab, chrome grille, ribbed cargo container, rear door frame)
    mb = MeshBuilder()
    sm_cab = mb.add_submesh("Cab", base_color=(0.76, 0.78, 0.80, 1.0), metallic=0.35, roughness=0.28)
    sm_box = mb.add_submesh("Cargo", base_color=(0.48, 0.43, 0.38, 1.0), metallic=0.28, roughness=0.48)
    sm_trim = mb.add_submesh("Chassis", base_color=(0.14, 0.15, 0.17, 1.0), metallic=0.45, roughness=0.55)
    sm_glass = mb.add_submesh("Glass", base_color=(0.06, 0.08, 0.11, 1.0), metallic=0.1, roughness=0.06, clearcoat=1.0)
    sm_tail = mb.add_submesh("Tail", base_color=(0.95, 0.15, 0.10, 1.0), metallic=0.0, roughness=0.2, emissive=(2.2, 0.2, 0.1))
    mb.add_box(sm_trim, (0, 0.42, 0.0), (2.10, 0.32, 7.10))
    mb.add_box(sm_cab, (0, 1.45, -2.45), (2.18, 1.75, 1.95))
    mb.add_box(sm_glass, (0, 1.78, -3.41), (1.92, 0.68, 0.08))
    mb.add_box(sm_box, (0, 1.95, 1.15), (2.34, 2.48, 4.95))
    # Rear door frame & side ribs
    mb.add_box(sm_trim, (0, 1.95, 3.63), (2.30, 2.44, 0.04))
    mb.add_box(sm_box, (0, 1.95, 3.65), (2.06, 2.18, 0.04))
    mb.add_box(sm_trim, (0, 1.95, 3.67), (0.06, 2.18, 0.04))
    for rz in (-0.8, 0.2, 1.2, 2.2, 3.2):
        mb.add_box(sm_trim, (1.18, 1.95, rz), (0.04, 2.38, 0.10))
        mb.add_box(sm_trim, (-1.18, 1.95, rz), (0.04, 2.38, 0.10))
    for sx in (-0.85, 0.85):
        mb.add_box(sm_tail, (sx, 0.62, 3.66), (0.36, 0.18, 0.06))
    mb.write("cargo_truck")

    build_wheel_mesh("traffic_wheel", tire_r=0.34, width=0.24, spoke_count=5, rim_col=(0.68, 0.70, 0.72, 1.0), caliper_col=(0.25, 0.25, 0.28, 1.0))


def build_helicopter():
    mb = MeshBuilder()
    sm_body = mb.add_submesh("Fuselage", base_color=(0.13, 0.15, 0.18, 1.0), metallic=0.55, roughness=0.32, clearcoat=0.4)
    sm_glass = mb.add_submesh("Canopy", base_color=(0.05, 0.09, 0.14, 1.0), metallic=0.15, roughness=0.05, clearcoat=1.0)
    sm_metal = mb.add_submesh("SkidsAndPods", base_color=(0.24, 0.26, 0.28, 1.0), metallic=0.82, roughness=0.35)
    sm_nav = mb.add_submesh("NavLights", base_color=(1.0, 0.25, 0.12, 1.0), metallic=0.0, roughness=0.1, emissive=(3.0, 0.4, 0.15))

    # Streamlined gunship hull along Z (-3.8 nose -> +5.2 tail tip)
    mb.add_sphere(sm_body, (0, 0.1, -0.3), 1.0, rings=12, segs=18, scale=(0.98, 0.92, 2.55))
    mb.add_sphere(sm_glass, (0, 0.22, -1.65), 0.74, rings=10, segs=14, scale=(0.95, 0.78, 1.38))
    # Twin turbine pods above cabin
    mb.add_cylinder(sm_body, (-0.42, 0.88, -0.5), (-0.42, 0.88, 1.15), 0.32, 0.28, segs=12)
    mb.add_cylinder(sm_body, (0.42, 0.88, -0.5), (0.42, 0.88, 1.15), 0.32, 0.28, segs=12)
    # Tapered tail boom & vertical fin
    mb.add_cylinder(sm_body, (0, 0.25, 1.25), (0, 0.42, 5.10), 0.38, 0.14, segs=12)
    mb.add_box(sm_body, (0, 0.72, 4.95), (0.12, 1.15, 0.62), rot_x=-0.32)
    mb.add_box(sm_body, (0, 0.40, 4.45), (1.45, 0.08, 0.38))
    # Stub wings + missile pods
    mb.add_box(sm_body, (0, 0.05, -0.25), (3.40, 0.14, 0.75))
    for wx in (-1.45, 1.45):
        mb.add_cylinder(sm_metal, (wx, -0.14, 0.22), (wx, -0.14, -0.82), 0.20, 0.20, segs=10)
        mb.add_box(sm_nav, (wx * 1.18, 0.05, -0.25), (0.14, 0.10, 0.16))
    # Landing skids
    for sx in (-0.82, 0.82):
        mb.add_cylinder(sm_metal, (sx, -1.15, -1.65), (sx, -1.15, 1.25), 0.055, 0.055, segs=8)
        mb.add_cylinder(sm_metal, (sx * 0.72, -0.62, -0.95), (sx, -1.15, -0.95), 0.045, 0.045, segs=8)
        mb.add_cylinder(sm_metal, (sx * 0.72, -0.62, 0.75), (sx, -1.15, 0.75), 0.045, 0.045, segs=8)
    mb.write("chopper_body")

    # Main Rotor
    mr = MeshBuilder()
    sm_hub = mr.add_submesh("RotorHub", base_color=(0.15, 0.16, 0.18, 1.0), metallic=0.8, roughness=0.3)
    sm_blade = mr.add_submesh("RotorBlade", base_color=(0.12, 0.12, 0.14, 1.0), metallic=0.3, roughness=0.45, double_sided=True)
    mr.add_cylinder(sm_hub, (0, -0.25, 0), (0, 0.28, 0), 0.16, 0.18, segs=12)
    for k in range(4):
        ang = k * math.pi * 0.5
        mr.add_box(sm_blade, (math.cos(ang) * 2.4, 0.22, math.sin(ang) * 2.4), (4.6, 0.03, 0.24), rot_y=-ang)
    mr.write("chopper_main_rotor")

    # Tail Rotor
    tr = MeshBuilder()
    sm_tr = tr.add_submesh("TailRotor", base_color=(0.20, 0.20, 0.22, 1.0), metallic=0.5, roughness=0.4, double_sided=True)
    for k in range(4):
        ang = k * math.pi * 0.5
        tr.add_box(sm_tr, (0, math.sin(ang) * 0.45, math.cos(ang) * 0.45), (0.04, 0.85, 0.10), rot_x=ang)
    tr.write("chopper_tail_rotor")


def build_environment_meshes():
    # 1) Palm Tree (curved leaning coconut trunk + 12 arching frond cards)
    mb = MeshBuilder()
    sm_trunk = mb.add_submesh("Trunk", base_color=(0.38, 0.29, 0.22, 1.0), metallic=0.0, roughness=0.88)
    sm_frond = mb.add_submesh("Fronds", base_color=(0.95, 0.96, 0.92, 1.0), metallic=0.0, roughness=0.52, tex_name="palm_frond", double_sided=True, alpha_cutout=True)
    segs = 10
    rings = []
    top_pos = (0, 0, 0)
    for i in range(segs + 1):
        t = i / segs
        cx = math.sin(t * math.pi * 0.55) * 1.15
        cy = t * 11.5
        r = 0.42 * (1.0 - 0.52 * t)
        ring = []
        for s in range(10):
            ang = 2.0 * math.pi * s / 10
            ring.append((cx + math.cos(ang) * r, cy, math.sin(ang) * r))
        rings.append(ring)
        top_pos = (cx, cy, 0.0)
    mb.add_loft(sm_trunk, rings, close_u=True)

    # 12 arching palm fronds from crown
    tx, ty, tz = top_pos
    for f in range(12):
        yaw = 2.0 * math.pi * f / 12.0 + (f % 2) * 0.14
        pitch = 0.18 if (f % 2 == 0) else -0.18
        ca, sa = math.cos(yaw), math.sin(yaw)
        pts = []
        # 5 segments along each arching frond
        for k in range(5):
            ft = k / 4.0
            dist = ft * 4.4
            arch_y = math.sin(ft * math.pi * 0.65) * 1.15 - (ft ** 2) * 1.95 + pitch * ft * 1.2
            fw = 1.15 * math.sin(0.2 + ft * 2.5)
            cx = tx + ca * dist
            cy = ty + arch_y
            cz = tz + sa * dist
            px = -sa * fw
            pz = ca * fw
            pts.append(((cx - px, cy - 0.12 * ft, cz - pz), (cx + px, cy - 0.12 * ft, cz + pz), 1.0 - ft))
        for k in range(4):
            a0, b0, v0 = pts[k]
            a1, b1, v1 = pts[k + 1]
            n = (0, 1, 0)
            i0 = mb.add_vertex(sm_frond, a0, n, (0.0, v0), 0.75 + 0.25 * (1 - v0))
            i1 = mb.add_vertex(sm_frond, b0, n, (1.0, v0), 0.75 + 0.25 * (1 - v0))
            i2 = mb.add_vertex(sm_frond, b1, n, (1.0, v1), 0.75 + 0.25 * (1 - v1))
            i3 = mb.add_vertex(sm_frond, a1, n, (0.0, v1), 0.75 + 0.25 * (1 - v1))
            mb.add_quad(sm_frond, i0, i1, i2, i3)
    mb.write("palm_tree")

    # 2) Street Lamp Pole
    mb = MeshBuilder()
    sm_pole = mb.add_submesh("SteelPole", base_color=(0.24, 0.26, 0.30, 1.0), metallic=0.82, roughness=0.34)
    sm_bulb = mb.add_submesh("LampGlow", base_color=(1.0, 0.92, 0.72, 1.0), metallic=0.0, roughness=0.1, emissive=(2.8, 2.2, 1.4))
    mb.add_cylinder(sm_pole, (0, 0, 0), (0, 0.45, 0), 0.22, 0.18, segs=10)
    mb.add_cylinder(sm_pole, (0, 0.45, 0), (0, 8.6, 0), 0.13, 0.08, segs=10)
    mb.add_cylinder(sm_pole, (0, 8.5, 0), (2.2, 9.1, 0), 0.075, 0.055, segs=8)
    mb.add_box(sm_pole, (2.35, 9.08, 0), (0.65, 0.12, 0.30))
    mb.add_box(sm_bulb, (2.35, 8.98, 0), (0.52, 0.06, 0.22))
    mb.write("street_lamp")

    # 3) Ferris Wheel Base + Rotating Rim
    fb = MeshBuilder()
    sm_steel = fb.add_submesh("PierSteel", base_color=(0.74, 0.76, 0.80, 1.0), metallic=0.75, roughness=0.35)
    for sz in (-2.4, 2.4):
        fb.add_cylinder(sm_steel, (-9.5, 0, sz), (0, 23.0, sz), 0.55, 0.38, segs=10)
        fb.add_cylinder(sm_steel, (9.5, 0, sz), (0, 23.0, sz), 0.55, 0.38, segs=10)
    fb.add_cylinder(sm_steel, (0, 23.0, -2.8), (0, 23.0, 2.8), 0.65, 0.65, segs=12)
    fb.write("ferris_base")

    fr = MeshBuilder()
    sm_rim = fr.add_submesh("WheelRim", base_color=(0.82, 0.84, 0.88, 1.0), metallic=0.80, roughness=0.30)
    sm_glow = fr.add_submesh("RimLights", base_color=(1.0, 0.68, 0.25, 1.0), metallic=0.0, roughness=0.1, emissive=(2.6, 1.5, 0.4))
    sm_cab = fr.add_submesh("Gondola", base_color=(0.86, 0.22, 0.24, 1.0), metallic=0.25, roughness=0.35)
    spokes = 18
    R = 19.5
    for i in range(spokes):
        a0 = 2.0 * math.pi * i / spokes
        a1 = 2.0 * math.pi * (i + 1) / spokes
        p0 = (math.cos(a0) * R, math.sin(a0) * R, -1.3)
        p1 = (math.cos(a1) * R, math.sin(a1) * R, -1.3)
        q0 = (math.cos(a0) * R, math.sin(a0) * R, 1.3)
        q1 = (math.cos(a1) * R, math.sin(a1) * R, 1.3)
        fr.add_cylinder(sm_rim, (0, 0, -1.3), p0, 0.14, 0.12, segs=6)
        fr.add_cylinder(sm_rim, (0, 0, 1.3), q0, 0.14, 0.12, segs=6)
        fr.add_cylinder(sm_glow, p0, p1, 0.22, 0.22, segs=6)
        fr.add_cylinder(sm_glow, q0, q1, 0.22, 0.22, segs=6)
        fr.add_cylinder(sm_rim, p0, q0, 0.15, 0.15, segs=6)
        fr.add_box(sm_cab, (math.cos(a0) * (R + 0.8), math.sin(a0) * (R + 0.8), 0), (1.35, 1.45, 1.75))
    fr.write("ferris_rim")

    # 4) Crate Obstacle
    mb = MeshBuilder()
    sm_c = mb.add_submesh("Crate", base_color=(0.95, 0.92, 0.86, 1.0), metallic=0.25, roughness=0.45, tex_name="crate_albedo")
    mb.add_box(sm_c, (0, 0.60, 0), (1.85, 1.20, 2.40))
    mb.write("crate")

    # 5) Gold Star Coin & Purple Gem
    mc = MeshBuilder()
    sm_gold = mc.add_submesh("GoldCoin", base_color=(0.96, 0.72, 0.12, 1.0), metallic=0.92, roughness=0.18, emissive=(0.45, 0.30, 0.02))
    mc.add_cylinder(sm_gold, (0, 0, -0.11), (0, 0, 0.11), 0.72, 0.72, segs=24)
    mc.add_cylinder(sm_gold, (0, 0, -0.14), (0, 0, 0.14), 0.44, 0.44, segs=5)
    mc.write("coin")

    mg = MeshBuilder()
    sm_gem = mg.add_submesh("Amethyst", base_color=(0.82, 0.22, 0.96, 1.0), metallic=0.2, roughness=0.08, clearcoat=1.0, emissive=(0.65, 0.12, 0.85))
    mg.add_cylinder(sm_gem, (0, 0.0, 0), (0, 0.68, 0), 0.56, 0.02, segs=8, cap1=False)
    mg.add_cylinder(sm_gem, (0, -0.68, 0), (0, 0.0, 0), 0.02, 0.56, segs=8, cap0=False)
    mg.write("gem")

    # 6) Skyscraper Tower & Boardwalk Shop & Sailboat & Umbrella & Mountain
    mb = MeshBuilder()
    sm_facade = mb.add_submesh("Skyscraper", base_color=(0.76, 0.80, 0.88, 1.0), metallic=0.35, roughness=0.24, tex_name="building_facade")
    sm_roof = mb.add_submesh("Roof", base_color=(0.18, 0.20, 0.24, 1.0), metallic=0.5, roughness=0.45)
    mb.add_box(sm_facade, (0, 18.0, 0), (15.0, 36.0, 15.0), uv_scale=(1.0, 1.8))
    mb.add_box(sm_facade, (0, 42.0, 0), (10.5, 12.0, 10.5), uv_scale=(0.8, 1.0))
    mb.add_cylinder(sm_roof, (0, 48.0, 0), (0, 56.0, 0), 0.22, 0.08, segs=8)
    mb.write("building_tall")

    sb = MeshBuilder()
    sm_shop = sb.add_submesh("Shop", base_color=(0.68, 0.64, 0.60, 1.0), metallic=0.0, roughness=0.68, tex_name="boardwalk_shop")
    sb.add_box(sm_shop, (0, 4.2, 0), (8.5, 8.4, 12.0), uv_scale=(1.0, 1.0))
    sb.write("boardwalk_shop")

    sl = MeshBuilder()
    sm_hull = sl.add_submesh("Hull", base_color=(0.92, 0.93, 0.94, 1.0), metallic=0.1, roughness=0.25)
    sm_sail = sl.add_submesh("Sail", base_color=(0.94, 0.93, 0.90, 1.0), metallic=0.0, roughness=0.7, double_sided=True)
    sl.add_loft(sm_hull, [
        [(0, 0.1, -3.5), (0, 1.1, -3.5), (0, 1.1, -3.5)],
        [(-1.2, 0.0, 0.0), (1.2, 0.0, 0.0), (1.35, 1.0, 0.0), (-1.35, 1.0, 0.0)][:3],
    ], close_u=False)
    sl.add_box(sm_hull, (0, 0.45, 0), (2.2, 0.95, 6.2))
    sl.add_cylinder(sm_hull, (0, 0.8, 0), (0, 8.2, 0), 0.09, 0.06, segs=8)
    v0 = sl.add_vertex(sm_sail, (0, 1.4, -0.1), (1, 0, 0), (0, 1))
    v1 = sl.add_vertex(sm_sail, (0, 1.4, 2.7), (1, 0, 0), (1, 1))
    v2 = sl.add_vertex(sm_sail, (0, 7.8, 0.2), (1, 0, 0), (0, 0))
    sl.add_tri(sm_sail, v0, v1, v2)
    sl.write("sailboat")

    um = MeshBuilder()
    sm_post = um.add_submesh("Post", base_color=(0.82, 0.80, 0.76, 1.0), metallic=0.3, roughness=0.5)
    sm_canopy = um.add_submesh("Umbrella", base_color=(0.90, 0.34, 0.18, 1.0), metallic=0.0, roughness=0.65, double_sided=True)
    um.add_cylinder(sm_post, (0, 0, 0), (0, 2.4, 0), 0.045, 0.04, segs=8)
    um.add_cylinder(sm_canopy, (0, 2.0, 0), (0, 2.6, 0), 1.65, 0.05, segs=10, cap0=False)
    um.write("beach_umbrella")

    mt = MeshBuilder()
    sm_m = mt.add_submesh("Mountain", base_color=(0.30, 0.36, 0.42, 1.0), metallic=0.0, roughness=0.92)
    # Organic sculpted terrain ridge grid (bounded strictly within x in [-42..+42], z in [-55..+55])
    nx, nz = 24, 24
    pts_grid = []
    for iz in range(nz + 1):
        fz = iz / nz
        z = -55.0 + fz * 110.0
        wz = math.sin(fz * math.pi)
        row = []
        for ix in range(nx + 1):
            fx = ix / nx
            x = -42.0 + fx * 84.0
            wx = math.sin(fx * math.pi)
            ridge = (
                26.0 * math.exp(-((x + 4.0) ** 2) / 380.0 - (z ** 2) / 900.0)
                + 19.0 * math.exp(-((x - 14.0) ** 2) / 260.0 - ((z - 22.0) ** 2) / 520.0)
                + 16.0 * math.exp(-((x + 16.0) ** 2) / 310.0 - ((z + 24.0) ** 2) / 600.0)
                + 3.2 * math.sin(x * 0.24) * math.cos(z * 0.19)
                + 1.6 * math.cos(x * 0.55 + z * 0.42)
            )
            y = -1.5 + max(0.0, ridge) * wx * wz
            row.append((x, y, z))
        pts_grid.append(row)
    # Compute smooth normals for terrain grid
    v_idx = [[0] * (nx + 1) for _ in range(nz + 1)]
    for iz in range(nz + 1):
        for ix in range(nx + 1):
            p = pts_grid[iz][ix]
            px0 = pts_grid[iz][max(0, ix - 1)]
            px1 = pts_grid[iz][min(nx, ix + 1)]
            pz0 = pts_grid[max(0, iz - 1)][ix]
            pz1 = pts_grid[min(nz, iz + 1)][ix]
            tx = np.array([px1[0] - px0[0], px1[1] - px0[1], px1[2] - px0[2]])
            tz = np.array([pz1[0] - pz0[0], pz1[1] - pz0[1], pz1[2] - pz0[2]])
            n = np.cross(tz, tx)
            n /= max(1e-6, np.linalg.norm(n))
            ao = 0.65 + 0.35 * min(1.0, max(0.0, p[1] / 26.0))
            v_idx[iz][ix] = mt.add_vertex(sm_m, p, n, (ix / nx, iz / nz), ao)
    for iz in range(nz):
        for ix in range(nx):
            mt.add_quad(sm_m, v_idx[iz][ix], v_idx[iz + 1][ix], v_idx[iz + 1][ix + 1], v_idx[iz][ix + 1])
    mt.write("mountain_ridge")

    # 7) Coastal Highway Guardrail Posts & Barrier Rail
    gb = MeshBuilder()
    sm_post = gb.add_submesh("BarrierPost", base_color=(0.76, 0.36, 0.30, 1.0), metallic=0.1, roughness=0.68)
    sm_rail = gb.add_submesh("BarrierRail", base_color=(0.82, 0.78, 0.72, 1.0), metallic=0.1, roughness=0.62)
    gb.add_box(sm_rail, (0, 0.68, 0), (0.24, 0.20, 30.0))
    gb.add_box(sm_rail, (0, 0.38, 0), (0.18, 0.14, 30.0))
    for pz in range(-12, 15, 6):
        gb.add_box(sm_post, (0, 0.46, float(pz)), (0.34, 0.92, 0.34))
    gb.write("coastal_barrier")


# ---------------------------------------------------------------------------
# 3. Android Adaptive Icons & Splash Logo
# ---------------------------------------------------------------------------

def generate_android_icons_and_splash():
    print("Generating Android app icons and splash artwork...")
    master_path = BRANDING_DIR / "app_icon_master.png"
    img = Image.open(master_path).convert("RGBA")
    img_512 = img.resize((512, 512), Image.Resampling.LANCZOS)
    img_512.save(PREVIEW_DIR / "play_store_icon_512.png")

    mipmaps = {
        "mipmap-mdpi": 48,
        "mipmap-hdpi": 72,
        "mipmap-xhdpi": 96,
        "mipmap-xxhdpi": 144,
        "mipmap-xxxhdpi": 192,
    }
    for folder, sz in mipmaps.items():
        mdir = ANDROID_RES / folder
        mdir.mkdir(parents=True, exist_ok=True)
        resized = img.resize((sz, sz), Image.Resampling.LANCZOS)
        resized.save(mdir / "ic_launcher.png")
        mask = Image.new("L", (sz, sz), 0)
        ImageDraw.Draw(mask).ellipse([2, 2, sz - 3, sz - 3], fill=255)
        rnd = Image.new("RGBA", (sz, sz), (0, 0, 0, 0))
        rnd.paste(resized, (0, 0), mask)
        rnd.save(mdir / "ic_launcher_round.png")

    fg_dir = ANDROID_RES / "drawable"
    fg_dir.mkdir(parents=True, exist_ok=True)
    fg = Image.new("RGBA", (432, 432), (10, 14, 24, 255))
    fg.paste(img.resize((360, 360), Image.Resampling.LANCZOS), (36, 36))
    fg.save(fg_dir / "ic_launcher_foreground.png")

    # Sleek 1280x720 widescreen splash screen using the master key art + crisp typography
    splash = Image.new("RGBA", (1280, 720), (10, 14, 28, 255))
    sd = ImageDraw.Draw(splash)
    for y in range(720):
        t = y / 719.0
        sd.line([(0, y), (1280, y)], fill=(int(12 + 34 * t), int(16 + 22 * t), int(34 + 28 * (1 - t)), 255))
    emblem = img.resize((340, 340), Image.Resampling.LANCZOS)
    emask = Image.new("L", (340, 340), 0)
    ImageDraw.Draw(emask).ellipse([6, 6, 333, 333], fill=255)
    splash.paste(emblem, (470, 96), emask)
    try:
        sf = ImageFont.truetype("C:/Windows/Fonts/impact.ttf", 84)
        sf2 = ImageFont.truetype("C:/Windows/Fonts/bahnschrift.ttf", 28)
    except Exception:
        sf = ImageFont.load_default()
        sf2 = sf
    sd.text((370, 466), "VICTOR EXTREME", fill=(255, 205, 52, 255), font=sf, stroke_width=5, stroke_fill=(8, 12, 22, 255))
    sd.text((488, 568), "VERSION 1.0  |  LOADING ENGINE...", fill=(225, 232, 248, 255), font=sf2)
    splash.save(fg_dir / "splash_screen.png")


if __name__ == "__main__":
    generate_textures()
    generate_font_and_ui_atlas()
    build_player_supercar()
    build_traffic_vehicles()
    build_helicopter()
    build_environment_meshes()
    generate_android_icons_and_splash()
    print("All VICTOR EXTREME assets generated successfully!")
