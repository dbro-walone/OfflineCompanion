"""Shared vector drawing of the KuroCat headphone cat (app icon + README art).

All shapes are authored in a 1254 x 1254 "source" space traced from the
reference icon; callers place them with a <g transform>.
"""

INK = "#1A1A1B"
BAND = "#34373F"
CUP = "#2C2F36"
CUP_IN = "#383C43"
LIME = "#CDF431"
CREAM = "#FBFAF3"
GOLD = "#F2B42A"
LEG = "#8E9396"
BG_TOP = "#DCE1DE"
BG_BOTTOM = "#BBC5C0"

# Icon tile bounds in source space (rounded square).
TILE = (41, 47, 1159, 1168)
TILE_RX = 255


def defs(prefix="kc"):
    return f'''<linearGradient id="{prefix}-tile" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="{BG_TOP}"/>
      <stop offset="1" stop-color="{BG_BOTTOM}"/>
    </linearGradient>'''


def tile(prefix="kc"):
    x, y, w, h = TILE
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{TILE_RX}" fill="url(#{prefix}-tile)"/>'


def notes():
    """Two lime eighth notes with a dark offset edge, upper left of the head."""
    def note(dx, dy, s, fill):
        return (f'<g transform="translate({dx} {dy}) scale({s})" fill="{fill}">'
                '<ellipse cx="0" cy="0" rx="34" ry="23" transform="rotate(-22)"/>'
                '<rect x="20" y="-96" width="13" height="96" rx="6"/>'
                '<path d="M26 -96 C52 -92 74 -78 84 -54 C88 -44 78 -40 72 -48 C62 -62 46 -70 26 -70 Z"/>'
                '</g>')
    out = []
    for fill, off in ((INK, 7), (LIME, 0)):
        out.append(note(232 + off, 334 + off, 1.0, fill))
        out.append(note(284 + off, 410 + off, 0.78, fill))
    return "\n".join(out)


def tail():
    return (f'<path d="M872 984 C982 978 994 904 1012 846 C1022 802 1040 776 1064 776" '
            f'fill="none" stroke="{INK}" stroke-width="72" stroke-linecap="round"/>')


def body():
    ears = (f'<path d="M366 450 L428 204 Q444 162 476 192 L590 314 Z" fill="{INK}"/>'
            f'<path d="M670 314 L784 192 Q816 162 832 204 L894 450 Z" fill="{INK}"/>')
    blob = (f'<path d="M630 298 C815 298 925 400 930 560 C934 690 964 780 958 868 '
            f'C956 960 900 1030 790 1044 C730 1050 680 1050 630 1050 C580 1050 530 1050 470 1044 C360 1030 304 960 302 868 C296 780 326 690 330 560 '
            f'C335 400 445 298 630 298 Z" fill="{INK}"/>')
    return ears + "\n" + blob


def legs():
    return (f'<g fill="none" stroke="{LEG}" stroke-width="9" stroke-linecap="round">'
            '<path d="M466 1040 C440 956 490 902 544 910 C558 930 560 990 556 1040"/>'
            '<path d="M794 1040 C820 956 770 902 716 910 C702 930 700 990 704 1040"/>'
            '</g>')


def face():
    out = []
    for cx in (515, 745):
        out.append(f'<circle cx="{cx}" cy="580" r="90" fill="{LIME}"/>')
        out.append(f'<circle cx="{cx}" cy="580" r="66" fill="{INK}"/>')
        out.append(f'<circle cx="{cx - 10}" cy="553" r="15" fill="#FFFFFF"/>')
    out.append(f'<g fill="none" stroke="#F4F4F2" stroke-width="7" stroke-linecap="round">')
    for (x1, y1, x2, y2) in ((386, 652, 474, 668), (380, 698, 476, 699), (388, 746, 476, 728)):
        out.append(f'<path d="M{x1} {y1} L{x2} {y2}"/>')
        out.append(f'<path d="M{1260 - x1} {y1} L{1260 - x2} {y2}"/>')
    out.append('</g>')
    return "\n".join(out)


def headphones():
    band = ('M322 540 C326 395 460 318 630 318 C800 318 934 395 938 540')
    cups = []
    for cx, ring in ((296, 306), (964, 954)):
        cups.append(f'<ellipse cx="{cx}" cy="585" rx="64" ry="112" fill="{CUP}" stroke="{INK}" stroke-width="9"/>')
        cups.append(f'<ellipse cx="{ring}" cy="585" rx="44" ry="86" fill="{CUP_IN}" stroke="{LIME}" stroke-width="15"/>')
    return (f'<path d="{band}" fill="none" stroke="{INK}" stroke-width="58" stroke-linecap="round"/>'
            f'<path d="{band}" fill="none" stroke="{BAND}" stroke-width="40" stroke-linecap="round"/>'
            f'<rect x="544" y="334" width="176" height="18" rx="9" fill="#FFFFFF"/>'
            + "\n" + "\n".join(cups))


def mouse():
    return (f'<g transform="rotate(-14 246 968)">'
            f'<rect x="176" y="896" width="140" height="160" rx="66" fill="{INK}"/>'
            f'<rect x="180" y="890" width="132" height="150" rx="62" fill="{CREAM}" stroke="{INK}" stroke-width="10"/>'
            f'<path d="M246 1022 L246 968" stroke="#A9ABA6" stroke-width="6" stroke-linecap="round"/>'
            f'<rect x="239" y="928" width="14" height="44" rx="7" fill="{GOLD}"/>'
            '</g>')


def ground():
    return '<ellipse cx="690" cy="1042" rx="320" ry="30" fill="#9FA6A2" opacity="0.55"/>'


def icon_art(with_tile=True, prefix="kc"):
    """Full app-icon composition in source space."""
    parts = [tile(prefix)] if with_tile else []
    parts += [ground(), tail(), body(), legs(), headphones(), face(), notes(), mouse()]
    return "\n".join(parts)


def icon_svg(full_bleed=False, size=1024, prefix="kc"):
    """Standalone icon SVG.

    full_bleed=False: macOS-style canvas, tile inset like the previous AppIcon.
    full_bleed=True: the tile fills the canvas (favicons, Linux, diagrams).
    """
    x, y, w, h = TILE
    if full_bleed:
        vb = f"{x} {y} {w} {h}"
        inner = icon_art(prefix=prefix)
    else:
        s = 912 / w
        vb = "0 0 1024 1024"
        inner = f'<g transform="translate({56 - x * s:.3f} {56 - y * s:.3f}) scale({s:.5f})">\n{icon_art(prefix=prefix)}\n</g>'
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="{vb}" role="img" aria-label="KuroCat">\n'
            f'<title>KuroCat</title>\n<defs>{defs(prefix)}</defs>\n{inner}\n</svg>\n')
