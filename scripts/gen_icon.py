import math
import os
import struct
import zlib

def clamp(x, lo=0.0, hi=1.0):
    return max(lo, min(hi, x))

def smoothstep(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0))
    return t * t * (3.0 - 2.0 * t)

def mix(a, b, t):
    return a + (b - a) * t

def mix3(a, b, t):
    return (mix(a[0], b[0], t), mix(a[1], b[1], t), mix(a[2], b[2], t))

def render_icon_rgba(size):
    buf = bytearray(size * size * 4)
    half = size * 0.5
    radius = size * 0.43
    for y in range(size):
        ny = (y + 0.5 - half) / radius
        for x in range(size):
            nx = (x + 0.5 - half) / radius
            d = math.hypot(nx, ny)
            # Soft shadow beneath orb
            ds = math.hypot(nx, ny - 0.14)
            shadow_a = 0.28 * (1.0 - smoothstep(0.65, 1.15, ds))
            # Sphere mask
            aa = clamp((1.0 - d) * radius * 0.9 + 0.5)
            # Background shadow
            r, g, b, a = 0.04, 0.08, 0.18, shadow_a

            if aa > 0.001:
                z = math.sqrt(max(0.0, 1.0 - min(1.0, d * d)))
                # Rich liquid aurora interior
                swirl1 = math.exp(-((nx + 0.34)**2 + (ny + 0.36)**2) * 2.1)
                swirl2 = math.exp(-((nx - 0.38)**2 + (ny - 0.32)**2) * 1.9)
                swirl3 = math.exp(-((nx - 0.18)**2 + (ny + 0.42)**2) * 2.8)
                base_top = (0.06, 0.13, 0.30)
                base_bot = (0.08, 0.20, 0.46)
                col = mix3(base_top, base_bot, clamp(ny * 0.5 + 0.5))
                col = mix3(col, (0.32, 0.78, 1.0), swirl1 * 0.85)
                col = mix3(col, (0.52, 0.44, 1.0), swirl2 * 0.78)
                col = mix3(col, (0.28, 0.95, 0.85), swirl3 * 0.55)

                # Inner waveform / pulse ring (representing live monitor)
                ring_d = abs(d - 0.56)
                ring = math.exp(-(ring_d / 0.055)**2)
                angle = math.atan2(ny, nx)
                # Sweep arc 240 deg
                arc_mask = smoothstep(-2.5, -2.1, angle) * (1.0 - smoothstep(1.3, 1.7, angle))
                ring_col = mix3((0.25, 0.90, 1.0), (0.68, 0.56, 1.0), clamp((nx + 0.7) * 0.75))
                col = mix3(col, ring_col, ring * (0.26 + 0.74 * arc_mask))

                # Center subtle pulse line
                wave_y = math.sin(nx * 5.6) * 0.12 * math.exp(-nx * nx * 2.2)
                wave = math.exp(-((ny - wave_y) / 0.048)**2) * (1.0 - smoothstep(0.32, 0.46, abs(nx)))
                col = mix3(col, (0.95, 0.99, 1.0), wave * 0.85)

                # Fresnel edge refraction + chromatic rim
                fresnel = (1.0 - z) ** 2.1
                rim_band = math.exp(-((d - 0.94) / 0.06)**2)
                col = (
                    col[0] + fresnel * (0.55 + 0.18 * clamp(-nx)),
                    col[1] + fresnel * 0.72,
                    col[2] + fresnel * (0.88 + 0.12 * clamp(nx)),
                )
                # Sharp glass rim
                col = mix3(col, (0.96, 0.99, 1.0), rim_band * 0.62)

                # Top-left glossy specular pill reflection
                hx = (nx + 0.28) * 1.15
                hy = (ny + 0.46) * 2.35
                spec = math.exp(-(hx * hx + hy * hy) * 3.2)
                col = mix3(col, (1.0, 1.0, 1.0), spec * 0.72)

                # Bottom bounce light
                bx = nx * 1.3
                by = (ny - 0.62) * 2.4
                bounce = math.exp(-(bx * bx + by * by) * 3.6)
                col = mix3(col, (0.56, 0.90, 1.0), bounce * 0.36)

                out_a = aa + a * (1.0 - aa)
                if out_a > 0:
                    r = (col[0] * aa + r * a * (1.0 - aa)) / out_a
                    g = (col[1] * aa + g * a * (1.0 - aa)) / out_a
                    b = (col[2] * aa + b * a * (1.0 - aa)) / out_a
                    a = out_a

            idx = (y * size + x) * 4
            buf[idx] = int(clamp(r) * 255 + 0.5)
            buf[idx + 1] = int(clamp(g) * 255 + 0.5)
            buf[idx + 2] = int(clamp(b) * 255 + 0.5)
            buf[idx + 3] = int(clamp(a) * 255 + 0.5)
    return bytes(buf)

def encode_png(size, rgba):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    raw = bytearray()
    stride = size * 4
    for y in range(size):
        raw.append(0)
        raw.extend(rgba[y * stride:(y + 1) * stride])
    idat = zlib.compress(bytes(raw), 9)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")

def write_ico(path, sizes_and_pngs):
    header = struct.pack("<HHH", 0, 1, len(sizes_and_pngs))
    entries = bytearray()
    offset = 6 + 16 * len(sizes_and_pngs)
    blobs = bytearray()
    for sz, png_bytes in sizes_and_pngs:
        bdim = 0 if sz >= 256 else sz
        entries.extend(struct.pack("<BBBBHHII", bdim, bdim, 0, 0, 1, 32, len(png_bytes), offset))
        blobs.extend(png_bytes)
        offset += len(png_bytes)
    with open(path, "wb") as f:
        f.write(header)
        f.write(entries)
        f.write(blobs)

out_dir = "/home/antigravity/LiquidGlassMonitor/src/LiquidGlassMonitor/Assets"
os.makedirs(out_dir, exist_ok=True)
frames = []
for sz in (256, 64, 48, 32, 16):
    png = encode_png(sz, render_icon_rgba(sz))
    frames.append((sz, png))
    if sz == 256:
        with open(os.path.join(out_dir, "app-icon.png"), "wb") as f:
            f.write(png)
write_ico(os.path.join(out_dir, "app-icon.ico"), frames)
print("Icons generated successfully.")
