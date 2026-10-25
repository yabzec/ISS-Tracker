"""
Genera include/world_map.h: mappa equirettangolare 1-bit per e-ink.
Coste piene, terre emerse retinate al 50%, oceano bianco.
Uso: pip install global-land-mask numpy pillow && python tools/gen_map.py
"""
import numpy as np
from global_land_mask import globe

W, H = 250, 100          # deve combaciare con MAP_W / MAP_H in config.h
LAT_TOP, LAT_BOTTOM = 80.0, -64.0   # 144° su 100 px = stessa scala di 360° su 250 px
SS = 4                   # supersampling per pixel


def land_mask():
    xs = (np.arange(W * SS) + 0.5) / (W * SS)
    ys = (np.arange(H * SS) + 0.5) / (H * SS)
    lon = -180 + xs * 360
    lat = LAT_TOP - ys * (LAT_TOP - LAT_BOTTOM)
    lon_g, lat_g = np.meshgrid(lon, lat)
    fine = globe.is_land(lat_g, lon_g)
    return fine.reshape(H, SS, W, SS).mean(axis=(1, 3)) >= 0.5


def render(land):
    ocean = ~land
    pad = np.pad(ocean, 1, mode="edge")
    near_ocean = pad[:-2, 1:-1] | pad[2:, 1:-1] | pad[1:-1, :-2] | pad[1:-1, 2:]
    coast = land & near_ocean
    yy, xx = np.mgrid[0:H, 0:W]
    dither = land & ((xx + yy) % 2 == 0)
    return coast | dither


def to_header(px):
    row_bytes = (W + 7) // 8
    out = []
    for y in range(H):
        for b in range(row_bytes):
            v = 0
            for bit in range(8):
                x = b * 8 + bit
                if x < W and px[y, x]:
                    v |= 0x80 >> bit
            out.append(v)
    lines = [", ".join(f"0x{v:02X}" for v in out[i:i + 16]) for i in range(0, len(out), 16)]
    body = ",\n  ".join(lines)
    return (
        "// Generato da tools/gen_map.py - non modificare a mano\n"
        "#pragma once\n#include <Arduino.h>\n\n"
        f"// {W}x{H}, lat {LAT_TOP}..{LAT_BOTTOM}, lon -180..180, MSB first\n"
        f"const uint8_t WORLD_MAP[{len(out)}] PROGMEM = {{\n  {body}\n}};\n"
    )


if __name__ == "__main__":
    px = render(land_mask())
    with open("include/world_map.h", "w") as f:
        f.write(to_header(px))
    try:
        from PIL import Image
        img = Image.fromarray(np.where(px, 0, 255).astype(np.uint8))
        img.resize((W * 3, H * 3), Image.NEAREST).save("tools/preview.png")
    except ImportError:
        pass
