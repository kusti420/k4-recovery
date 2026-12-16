"""Generate minui resources from sibling recovery-ui and IchthysOS checkouts."""
from pathlib import Path
import struct
import subprocess
import zipfile

from playwright.sync_api import sync_playwright

root = Path(__file__).resolve().parents[2]
images = root / 'res-xxhdpi/images'
source = root.parent / 'recovery-ui/index.html'
animation = root.parent / 'IchthysOS/files/device/google/cuttlefish/shared/phone/bootanimation.zip'


def png(name, data, width, height):
    # minui expects 8-bit RGB, without alpha.
    if data[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack_from('>IIBB', data, 16) != (width, height, 8, 2):
        raise ValueError(f'Unexpected PNG header for {name}')
    (images / f'custom_{name}.png').write_bytes(data)


def fish():
    with zipfile.ZipFile(animation) as z:
        frames = [f'part0/{i:04d}.png' for i in range(1, 30)]
        assert sorted(f for f in z.namelist() if f.startswith('part0/') and f.endswith('.png')) == frames
        data = b''.join(z.read(f) for f in frames)
    png('fish', subprocess.run([
        'ffmpeg', '-loglevel', 'error', '-threads', '1', '-filter_threads', '1',
        '-f', 'image2pipe', '-c:v', 'png', '-i', 'pipe:0', '-vf',
        'scale=256:256,crop=256:128,format=rgb24,tile=1x29',
        '-frames:v', '1', '-threads', '1', '-c:v', 'png', '-f', 'image2pipe', 'pipe:1'
    ], input=data, capture_output=True, check=True).stdout, 256, 128 * 29)


def render(browser, name, selector, width, height):
    page = browser.new_page(viewport={'width': width, 'height': height})
    page.goto(source.as_uri())
    page.evaluate('selector => document.body.replaceChildren(document.querySelector(selector))', selector)
    page.add_style_tag(content="""
        body {background:black; display:block; place-items:normal; zoom:2.8125;}
        section {margin:0; height:88.888889px; padding-left:21.333333px;}
        .round {display:none;}
        .grid {grid-template-columns:1fr;grid-template-rows:repeat(8,128px);gap:0;}
        .tile {pointer-events:none; padding:17.066667px;}
    """)
    if name == 'tiles':
        assert page.locator('.tile').count() == 8
        assert not page.locator('.tile:hover').count()
    png(name, page.screenshot(), width, height)
    page.close()


if __name__ == '__main__':
    fish()
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path='/usr/bin/chromium')
        render(browser, 'title', 'section', 1080, 250)
        render(browser, 'tiles', '.grid', 474, 2880)
        browser.close()
