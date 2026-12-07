"""Bake the silver sheet, four smoke wisps and a metal glint as mipmapped RGBA8 DDS."""
from argparse import ArgumentParser
from math import exp, floor, sin
from PIL import Image
from pathlib import Path
from struct import pack


def smooth(x):
    x = min(max(x, 0.0), 1.0)
    return x*x*(3.0-2.0*x)


def mix(a, b, t):
    return a+(b-a)*t


def noise(x, y):
    def lattice(i, j):
        h = ((i*13007) ^ (j*33149))*2654435761
        return ((h ^ (h >> 13)) & 65535)/65535
    ix, iy = floor(x), floor(y)
    fx, fy = smooth(x-ix), smooth(y-iy)
    return mix(mix(lattice(ix, iy), lattice(ix+1, iy), fx),
               mix(lattice(ix, iy+1), lattice(ix+1, iy+1), fx), fy)


def rgba(*channels):
    return bytes(round(min(1.0, max(0.0, value))*255) for value in channels)


def silver_sampler():
    # The authored map has generous transparent margins. Register its outer lip with
    # the tip UV, leaving a small gutter for bilinear filtering at the exposed edge.
    source = Image.open(Path(__file__).resolve().parents[1] / "art" / "Silver-veil.png").convert("RGBA")
    width, height = 2048, 512
    samples = source.crop((0, 185, source.width, 548)).resize((width,height), Image.Resampling.LANCZOS).load()

    def shade(u, v):
        r,g,b,a = samples[min(width-1,int(u*width)), min(height-1,int(v*height))]
        luma = (0.21*r + 0.72*g + 0.07*b) / 255
        glint = smooth((luma-0.46)/0.34)
        wear = 0.57 + 0.43*smooth(u/0.36)
        density = (0.19 + 0.75*glint) * wear
        # A localized contact flash keeps the freshest part visibly connected to the tip.
        contact = exp(-((1-u)/0.075)**2 - ((v-0.037)/0.028)**2)
        sheet = a/255 * min(1, density + 0.58*contact)
        # Keep the inner haze on the swept surface as the billboard wisps drift away.
        flow = v + 0.10*sin(6*u+4*v) + 0.04*sin(15*u-3*v)
        grain = noise(6*u + 2*flow, flow*12)
        fold = exp(-((flow-0.42-0.15*sin(4*u))/0.18)**2)
        fray = exp(-((flow-0.67-0.13*sin(7*u+1))/0.06)**2)
        envelope = smooth(u/0.25)*smooth((1-u)/0.10)*smooth(v/0.14)*smooth((1-v)/0.23)
        mist = envelope*(0.23*fold + 0.16*fray)*(0.32+0.68*grain)*(1-sheet)
        alpha = sheet + mist
        light = 0.52 + 0.23*grain
        def composite(channel, flash, tint):
            surface = min(1, channel/255 + 0.18*glint + flash*contact)
            return (surface*sheet + light*tint*mist)/alpha if alpha > 0 else 0
        return rgba(composite(r,0.32,0.96), composite(g,0.32,0.97), composite(b,0.35,1.0), alpha)
    return shade


def smoke(u, v):
    # Four independently warped wisps with transparent gutters for texture filtering.
    tile = int(u*2)+2*int(v*2)
    x, y = (u*2 % 1)*2-1, (v*2 % 1)*2-1
    n = noise(2.2*x+tile*8, 1.3*y+3)
    yy = y + 0.29*sin(2.6*x+tile) + 0.32*(n-0.5)
    cloud = (0.62*noise(1.65*x+11*tile, 4.8*yy+1)
             + 0.26*noise(3.4*x+2*n, 11*yy+7*tile) + 0.12*noise(10*x+tile, 21*yy))
    edge = smooth((0.96-abs(x))/0.55)*smooth((0.96-abs(y))/0.34)
    filament = exp(-((yy-0.14*sin(4.5*x+tile)-0.20)/0.115)**2)
    veil = edge*exp(-2.3*yy*yy)*smooth((cloud-0.23)*2.0)*(0.54+0.14*filament)
    light = 0.44+0.35*cloud+0.12*filament
    return rgba(0.92*light, 0.96*light, light, veil)


def glint(u, v):
    tile = int(2*u) + 2*int(2*v)
    x, y = 2*(2*u % 1)-1, 2*(2*v % 1)-1
    facet = smooth((1-abs(x)*1.85-abs(y)*(2.15+0.37*tile))*4)
    if tile & 1:
        facet += 0.62*smooth((1-abs(x+0.66)*7-abs(y-0.54)*9)*3)
    if tile & 2:
        facet += 0.42*smooth((1-abs(x-0.55)*8-abs(y+0.45)*10)*3)
    halo = exp(-10*x*x-20*y*y)*smooth((1-max(abs(x), abs(y)))*6)
    k = 0.55+0.45*facet
    return rgba(0.92*k, 0.95*k, k, 0.90*facet+0.13*halo)


def bake(path, width, height, shade):
    levels = max(width, height).bit_length()
    header = pack("<31I", 124, 0x2100F, height, width, width*4, 0, levels,
                  *([0]*11), 32, 0x41, 0, 32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000,
                  0x401008, 0, 0, 0, 0)
    texels = [shade((x+0.5)/width, (y+0.5)/height) for y in range(height) for x in range(width)]
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as out:
        out.write(b"DDS "+header)
        out.write(b"".join(texels))
        for _ in range(1, levels):
            w, h = max(1, width//2), max(1, height//2)
            small = []
            for y in range(h):
                for x in range(w):
                    block = [texels[min(height-1, 2*y+dy)*width+min(width-1, 2*x+dx)]
                             for dy in (0,1) for dx in (0,1)]
                    a = sum(p[3] for p in block)
                    rgb = [round(sum(p[c]*p[3] for p in block)/a) if a else 0 for c in range(3)]
                    small.append(bytes([*rgb, round(a/4)]))
            texels, width, height = small, w, h
            out.write(b"".join(texels))


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="Path to Silver.dds")
    target = parser.parse_args().output
    bake(target, 2048, 512, silver_sampler())
    bake(target.with_name("Smoke.dds"), 512, 512, smoke)
    bake(target.with_name("Filing.dds"), 128, 128, glint)
