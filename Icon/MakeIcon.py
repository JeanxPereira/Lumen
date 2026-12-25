"""Writes Lumen.icon, the Icon Composer document of Lumen's icon: ink on paper in Light, a prism's light in Dark.

    python Icon/MakeIcon.py [pixels of a layer, 2048 by default]
    python Icon/MakeIcon.py --ico <icserver.exe>

The second writes Lumen.ico, the icon of the Windows program, from the Dark icon as Icon-Composer's server draws it.

The light is the caustic of Caustic.json turned to point right, its fronts straightened into the tip of a
play sign, and set on Apple's icon grid: the tip on the circle of radius 256, the ends of the arms on the
circle of radius 410.
"""
import io, json, os, struct, subprocess, sys, tempfile
import numpy as np
from PIL import Image
import Caustic

HERE = os.path.dirname(os.path.abspath(__file__))
PLAY = dict(outerSlope=1.25, outerRadius=125.0, innerSlope=2.9, innerRadius=190.0,
            along=1.12, away=0.97, band=1.15, lobe=0.88)
TIP, ENDS, ARM = 256.0, 410.0, 300.0   # the grid's circles, and where an arm's light ends before `away`


def placed(p):
    """The box of the 1024 square that the icon shows, before it is mirrored."""
    d = ARM * p['away']
    x = np.hypot(p['outerRadius'], p['outerSlope'] * d) - p['outerRadius']
    a, b, c = x * x + d * d, -2 * TIP * x, TIP ** 2 - ENDS ** 2
    k = (-b + np.sqrt(b * b - 4 * a * c)) / (2 * a)
    left, half = p['outerVertex'] - (512 - TIP) / k, 512 / k
    return left, Caustic.AXIS + 0.5 - half, left + 2 * half, Caustic.AXIS + 0.5 + half


def eased(values, times=2):
    """A front's knots, smoothed: straightened fronts show the joints that the reference's round ones hid."""
    v = np.array(values, float)
    for _ in range(times):
        v[1:-1] = (v[:-2] + 2 * v[1:-1] + v[2:]) / 4
    return v


def light(n, zoom=1.0, **change):
    p = {**Caustic.load(os.path.join(HERE, 'Caustic.json')), **PLAY}
    for name in ('crest', 'outWidth', 'outShape', 'core', 'inWidth'):
        p[name] = eased(p[name])
    x0, y0, x1, y1 = placed(p)
    cx, cy, half = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2 / zoom
    box = (cx - half, cy - half, cx + half, cy + half)
    return Caustic.render({**p, **change}, n, box=box)[:, ::-1]


def dispersed(n, zoom=1.0, samples=13):
    """The light through a prism: red bends least and its fronts open widest, violet closes most."""
    total, white = np.zeros((n, n, 3)), np.zeros(3)
    for t in np.linspace(-1, 1, samples):
        hue = np.exp(-((t - np.array([-0.62, 0.0, 0.62])) / 0.42) ** 2)
        s = 0.15 * t
        total += hue * light(n, zoom, outerSlope=PLAY['outerSlope'] + s, innerSlope=PLAY['innerSlope'] + 2.6 * s,
                             along=PLAY['along'] + s)[..., None]
        white += hue
    v = total / white
    grey = v.mean(2, keepdims=True)
    return np.clip(grey + (v - grey) * 1.5, 0, 1)


def eight(v, seed=0):
    r = np.random.default_rng(seed)
    noise = (r.random(v.shape) - r.random(v.shape)) * 0.5 * (v > 0.5 / 255)
    return np.clip(v * 255 + 0.5 + noise, 0, 255).astype('uint8')


def save(path, colour, alpha):
    n = alpha.shape[0]
    rgb = np.broadcast_to(np.asarray(colour, float), (n, n, 3)) if np.ndim(colour) < 3 else colour
    Image.fromarray(np.dstack([(rgb * 255 + 0.5).astype('uint8'), eight(alpha)]), 'RGBA').save(path)


def special(base, **by):
    return [{'value': base}] + [{'appearance': a, 'value': v} for a, v in by.items()]


def document(folder, images, fill, image, glass=False):
    os.makedirs(os.path.join(folder, 'Assets'), exist_ok=True)
    for file, (colour, alpha) in images.items():
        save(os.path.join(folder, 'Assets', file), colour, alpha)
    doc = {
        'fill-specializations': fill,
        'groups': [{
            'layers': [{'glass': glass, 'image-name-specializations': image, 'name': 'Light',
                        'position': {'scale': 1024 / next(iter(images.values()))[1].shape[0],
                                     'translation-in-points': [0, 0]}}],
            'name': 'Light', 'shadow': {'kind': 'none', 'opacity': 0.5}, 'specular': glass,
            'translucency': {'enabled': False, 'value': 0.5}}],
        'supported-platforms': {'squares': 'shared'}}
    with open(os.path.join(folder, 'icon.json'), 'w', newline='\n') as f:
        json.dump(doc, f, indent=2)


def drawn(server, size, zoom):
    """The Dark icon at `size` pixels, its light `zoom` times larger, as Icon-Composer draws it."""
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'Lumen.icon')
        write(path, 1024, zoom)
        core = subprocess.Popen([server], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

        def ask(line):
            core.stdin.write((line + '\n').encode()); core.stdin.flush()
            told = core.stdout.readline().decode().split()
            if not told or told[0] == 'err':
                raise RuntimeError(line + ': ' + ' '.join(told))
            return told
        try:
            if core.stdout.readline().strip() != b'ready':
                raise RuntimeError('the server did not start')
            ask('open ' + path.replace(os.sep, '/'))
            w, h, x, y, _, count = ask(f'render {size} dark macOS 0 0 0 0')[1:]
            picture = Image.frombytes('RGBA', (int(w), int(h)), core.stdout.read(int(count)))
        finally:
            core.stdin.close(); core.wait(10)
        whole = Image.new('RGBA', (size, size))
        whole.paste(picture, (int(x), int(y)))
        return whole


def ico(path, images):
    blobs = []
    for image in images:
        b = io.BytesIO(); image.save(b, 'PNG'); blobs.append(b.getvalue())
    at = 6 + 16 * len(images)
    with open(path, 'wb') as f:
        f.write(struct.pack('<HHH', 0, 1, len(images)))
        for image, b in zip(images, blobs):
            f.write(struct.pack('<BBBBHHII', image.width % 256, image.height % 256, 0, 0, 1, 32, len(b), at)); at += len(b)
        f.writelines(blobs)


def write(path, n, zoom=1.0):
    white, rgb = light(n, zoom), dispersed(n, zoom)
    top = rgb.max(2)
    black = {'solid': 'extended-gray:0.00000,1.00000'}
    paper = {'linear-gradient': ['extended-gray:1.00000,1.00000', 'extended-gray:0.90000,1.00000']}
    document(path, {'Ink.png': ((0, 0, 0), white), 'Prism.png': (rgb / np.maximum(top, 1e-4)[..., None], top), 'Light.png': ((1, 1, 1), white)},
             special(paper, dark=black, tinted=black), special('Ink.png', dark='Prism.png', tinted='Light.png'))


if __name__ == '__main__':
    if sys.argv[1:2] == ['--ico']:
        # Small sizes come closer to the light, which would be a speck otherwise.
        big = {zoom: drawn(sys.argv[2], 1024, zoom) for zoom in (1.0, 1.15, 1.3)}
        ico(os.path.join(HERE, 'Lumen.ico'), [big[1.0 if s >= 128 else 1.15 if s >= 48 else 1.3].resize((s, s), Image.LANCZOS)
                                              for s in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
    else:
        write(os.path.join(HERE, 'Lumen.icon'), int(sys.argv[1]) if len(sys.argv) > 1 else 2048)
