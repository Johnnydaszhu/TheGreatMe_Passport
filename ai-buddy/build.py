"""Stage the X622 source and assets in a fresh SDK ble-session project."""
from pathlib import Path
import shutil
import sys
import argparse
import json
import subprocess
import tempfile

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont


def launcher_icon(path):
    # Match the pixel face in the header on the device.
    im = Image.new('RGB', (32, 32), '#050200')
    draw = ImageDraw.Draw(im)
    for x, y, w, h, color in [
        (7, 11, 18, 12, '#ff9d00'), (9, 13, 14, 7, '#050200'),
        (12, 15, 2, 3, '#ffb000'), (18, 15, 2, 3, '#ffb000'),
        (15, 9, 2, 2, '#ff9d00'), (14, 8, 4, 1, '#ff9d00'),
        (5, 14, 2, 5, '#ff9d00'), (25, 14, 2, 5, '#ff9d00')
    ]:
        draw.rectangle((x, y, x+w-1, y+h-1), fill=color)
    im.resize((512, 512), Image.Resampling.NEAREST).save(path)


def build_font(app, fonts):
    packed = (fonts / 'PassportMatrix16.b1').read_bytes()
    if len(packed) % 34:
        raise ValueError('Truncated 16x16 font')
    glyphs = {int.from_bytes(packed[i:i+2], 'big'): packed[i+2:i+34]
              for i in range(0, len(packed), 34)}
    fallback = app / 'launcher/app-font.ttf'
    with TTFont(fallback) as font:
        available = set(font.getBestCmap())
    face = ImageFont.truetype(fallback, 64)
    resources = app / 'resources'
    resources.mkdir(exist_ok=True)
    shutil.copyfile(fonts / 'SourceHanSans-LICENSE.txt', resources / 'font-license.txt')
    shutil.copyfile(app / 'launcher/CUSTOM-FONT-LICENSE.txt', resources / 'fallback-license.txt')
    # Keep these ranges in sync with glyph() in screen.h.
    with (resources / 'text.b1').open('wb') as out:
        for start, end in [(32, 127), (0x2000, 0x2100), (0x2190, 0x21a0),
                           (0x3000, 0x3100), (0xff00, 0xff70), (0x4e00, 0xa000),
                           (0x25cb, 0x25cc)]:
            for cp in range(start, end):
                if cp in glyphs or cp not in available:
                    out.write(glyphs.get(cp, glyphs[ord('?')]))
                    continue
                canvas = Image.new('L', (64, 64))
                x0, y0, x1, y1 = face.getbbox(chr(cp), anchor='ls')
                xy = ((64-x1-x0)//2, min(64-y1, max(-y0, 56)))
                ImageDraw.Draw(canvas).text(xy, chr(cp), fill=255, font=face, anchor='ls')
                mask = canvas.resize((16, 16), Image.Resampling.NEAREST)
                out.write(mask.convert('1', dither=Image.Dither.NONE).tobytes())


def stage(app):
    src = Path(__file__).resolve().parent
    for name in ['main.c', 'codec.h', 'screen.h', 'product_input.h', 'app.json',
                 'workflow.json', 'README.md', 'tests/app_test.c', 'tests/test.py',
                 'tests/wasm.cjs']:
        (app / name).parent.mkdir(exist_ok=True)
        shutil.copyfile(src / name, app / name)
    launcher_icon(app / 'launcher/icon.png')
    build_font(app, src.parent / 'assets/fonts')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sdk', type=Path, help='Path to XApp SDK sdk-2026.12.04.1')
    parser.add_argument('--offline', action='store_true', help='Only use cached SDK dependencies')
    args = parser.parse_args()
    sdk = args.sdk.resolve()
    release = json.loads((sdk / 'sdk-release.json').read_text(encoding='utf-8'))
    if release['git_tag'] != 'sdk-2026.12.04.1':
        parser.error('Use the XApp SDK tag sdk-2026.12.04.1 (API 2.19)')
    src = Path(__file__).resolve().parent
    manifest = json.loads((src / 'app.json').read_text(encoding='utf-8'))
    output = src.parent / 'build/ai-buddy/thegreatme.xapp'
    output.parent.mkdir(parents=True, exist_ok=True)
    work = sdk / 'work'
    work.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='buddy-', dir=work) as tmp:
        app = Path(tmp) / 'thegreatme'

        def workflow(command, *flags):
            cmd = [sys.executable, 'tools/workflow.py', command, '--app', str(app), *flags]
            if args.offline:
                cmd.append('--offline')
            subprocess.run(cmd, cwd=sdk, check=True)

        workflow('prepare', '--id', manifest['id'], '--name', manifest['name'],
                 '--name-zh', manifest['launcher']['names']['zh'], '--template', 'ble-session',
                 '--capabilities', 'gfx,ble,stream,device,storage')
        stage(app)
        workflow('build', '-o', str(output))


if __name__ == '__main__':
    main()
