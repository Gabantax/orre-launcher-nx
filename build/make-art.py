#!/usr/bin/env python3
"""Export the Orre brand assets. Run with python3 build/make-art.py (CairoSVG and Pillow)."""
from base64 import b64encode
from io import BytesIO
from pathlib import Path

import cairosvg
from PIL import Image

BUILD = Path(__file__).resolve().parent
ROOT = BUILD.parent
BRAND = ROOT / 'docs/brand'


def svg_body(name):
    # Inline both drawings so the exported logo works without linked files or fonts.
    svg = (BUILD / name).read_text(encoding='utf-8')
    return svg.split('</title>', 1)[1].rsplit('</svg>', 1)[0]


def drawing(width, height, content):
    return f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink"
     width="{width}" height="{height}" viewBox="0 0 {width} {height}">
  <title>Orre Launcher</title>
  {content}
</svg>
'''


def render(svg, scale=1):
    png = cairosvg.svg2png(bytestring=svg.encode(), scale=scale)
    return Image.open(BytesIO(png))


def main():
    icon = (BUILD / 'icon.svg').read_text(encoding='utf-8')
    mark = render(icon, 2)
    mark.resize((1024, 1024), Image.Resampling.LANCZOS).save(BUILD / 'icon.png')
    mark.resize((256, 256), Image.Resampling.LANCZOS).save(ROOT / 'src/assets/brand-mark.png')
    mark.save(BUILD / 'icon.ico', sizes=[(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
    mark.save(BUILD / 'icon.icns')

    symbol = svg_body('icon.svg')
    text = svg_body('wordmark.svg')
    lockup = f'''<g transform="scale(.625)">{symbol}</g>
  <g transform="translate(334 39)">{text}</g>'''
    logo = drawing(1040, 320, lockup)
    (BRAND / 'orre-launcher.svg').write_text(logo, encoding='utf-8')
    render(logo, 2).save(BRAND / 'orre-launcher.png')

    avatar = drawing(1024, 1024, f'''<rect width="1024" height="1024" fill="#1e1137"/>
  <g transform="translate(64 64) scale(1.75)">{symbol}</g>''')
    render(avatar).save(BRAND / 'avatar.png')

    backdrop = b64encode((BRAND / 'orre-dusk.png').read_bytes()).decode()
    banner = drawing(2172, 724, f'''<image width="2172" height="724" xlink:href="data:image/png;base64,{backdrop}"/>
  <g transform="translate(514 148) scale(1.1)">{lockup}</g>''')
    render(banner).save(BRAND / 'banner.png')


if __name__ == '__main__':
    main()
