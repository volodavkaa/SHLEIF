"""Bake the two original elemental ribbon maps and their four particle atlases."""
from argparse import ArgumentParser
from math import exp, sin
from pathlib import Path
from PIL import Image
from make_texture import bake, noise, rgba, smooth


def ribbon(style):
    art = Path(__file__).resolve().parents[1] / "art" / (style + "-veil.png")
    source = Image.open(art).convert("RGBA")
    alpha = source.getchannel("A")
    _, top, _, bottom = alpha.point(lambda a: 255 if a > 32 else 0).getbbox()
    width, height = 2048, 512
    pixels = source.crop((0, top-5, source.width, bottom+8)).resize(
        (width,height), Image.Resampling.LANCZOS).load()
    fire = style == "Ember"
    lip = (1.0, .63, .18) if fire else (.77, .93, 1.0)

    def sample(u,v):
        r,g,b,a = pixels[int(u*width),int(v*height)]
        energy = (max(r,g,b)/255)**1.5
        body = a/255 * (.29 + .59*energy) * (.65 + .35*u)
        line = .64*exp(-((v-.026-.006*sin(10*u))/.012)**2) * smooth(u/.18)
        contact = .82*exp(-((1-u)/.073)**2 - ((v-.032)/.044)**2)
        rim = min(1, line+contact)*(1-body)
        alpha = body + rim
        fade = smooth((1-v)/.09)
        if alpha < .001: return bytes(4)
        color = [(channel/255*body + tint*rim)/alpha for channel,tint in zip((r,g,b),lip)]
        return rgba(*color,alpha*fade)
    return sample


def tile_point(u,v):
    return int(2*u)+2*int(2*v), 2*(2*u%1)-1, 2*(2*v%1)-1


def heat(u,v):
    k,x,y = tile_point(u,v)
    n = noise(3*x+k*9, 3*y)
    flow = y + .37*sin(3*x+k) + .16*sin(6*x+2*k) + .29*(n-.5)
    edge = smooth((.96-abs(x))/.42)*smooth((.96-abs(y))/.30)
    membrane = exp(-(flow/.45)**2)
    rim = exp(-((abs(flow)-.23)/.079)**2)
    breakup = smooth((noise(3.3*x+k*11,6.2*flow)-.15)*1.65)
    return rgba(.70+.30*rim,.16+.32*rim+.10*n,.034+.079*rim, edge*breakup*(.27*membrane+.37*rim))


def cinder(u,v):
    k,x,y = tile_point(u,v)
    y += .12*x*x + .08*sin(3*x+k)
    streak = exp(-((x-.1)/(.48+.07*k))**2 - (y/(.13+.025*k))**2)
    head = exp(-((x-.18)/.18)**2 - (y/.19)**2)
    return rgba(1,.28+.65*head,.045+.41*head,
                smooth((1-max(abs(x),abs(y)))*6)*min(1,streak+.32*head))


def frost_mist(u,v):
    k,x,y = tile_point(u,v)
    flow = y + .30*sin(2.7*x-k) + .16*(noise(x*4+k, y*3)-.5)
    haze = exp(-2.7*flow*flow)
    crystals = noise(12*x+3*k, 20*y)
    edge = smooth((.96-abs(x))/.38)*smooth((.96-abs(y))/.38)
    fiber = exp(-((flow-.17*sin(6*x+k))/.10)**2)
    return rgba(.39+.32*fiber, .65+.22*fiber, .86+.14*crystals,
                edge*haze*(.13+.29*noise(4*x,5*flow+k)+.16*fiber))


def shard(u,v):
    k,x,y = tile_point(u,v)
    # A chipped, asymmetric crystal with two planar faces and a narrow specular seam.
    axis = y - .14*x
    half = max(0, min((x+.80)*(.56+.065*k), (.75-x)*(.32+.06*k)))
    coverage = smooth((half-abs(axis))*26)*smooth((x+.8)*20)*smooth((.75-x)*24)
    face = .30 if axis > 0 else .68
    seam = exp(-(axis/.035)**2)+.6*exp(-((abs(axis)-half)/.035)**2)
    return rgba(.18+face*.45+.52*seam,.43+face*.48+.30*seam,.71+.28*face+.21*seam,coverage*(.70+.25*face))


if __name__ == "__main__":
    args = ArgumentParser(description=__doc__)
    args.add_argument("output", type=Path)
    target = args.parse_args().output
    for style in ("Ember","Rime"):
        bake(target/(style+".dds"),2048,512,ribbon(style))
    for name,size,shader in (("Heat",512,heat),("Cinder",128,cinder),
                             ("FrostMist",512,frost_mist),("IceShard",128,shard)):
        bake(target/(name+".dds"),size,size,shader)
