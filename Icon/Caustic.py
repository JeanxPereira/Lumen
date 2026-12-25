"""The light of Lumen's icon: a caustic of two hyperbolic fronts, evaluated at any resolution.

Units are those of a 1024 square with the axis of symmetry at y = 512. The outer front is a hard edge with
light trailing behind it; the inner front is a crest with light on both sides. What varies along
a front (brightness, widths) is a natural cubic spline over a few knots, held in Caustic.json.
"""
import json
import numpy as np

AXIS = 512.0
D = np.array([0, 25, 50, 80, 120, 170, 230, 290, 340.])          # knots by distance from the axis
X = np.array([325, 350, 375, 395, 410, 430, 460, 500, 550, 600, 650, 700.])  # knots along the axis
CURVES = [('edge', D), ('edgeWidth', D), ('edgeShape', D), ('crest', X), ('outWidth', X), ('outShape', X),
          ('core', X), ('inWidth', X)]
SCALARS = ['outerVertex', 'outerRadius', 'outerSlope', 'innerVertex', 'innerRadius', 'innerSlope', 'innerSoft', 'knee']


def spline(knots, at):
    """The matrix that takes values at the knots to a natural cubic spline at `at`, linear outside."""
    n = len(knots); h = np.diff(knots)
    a = np.eye(n); b = np.zeros((n, n))
    for i in range(1, n - 1):
        a[i, i - 1:i + 2] = h[i - 1], 2 * (h[i - 1] + h[i]), h[i]
        b[i, i - 1:i + 2] = 6 / h[i - 1], -6 / h[i - 1] - 6 / h[i], 6 / h[i]
    m = np.linalg.solve(a, b)
    q = np.clip(at, knots[0], knots[-1]).ravel()
    i = np.clip(np.searchsorted(knots, q) - 1, 0, n - 2); t = (q - knots[i]) / h[i]
    e = np.eye(n); w = (h[i] ** 2 / 6)[:, None]; t = t[:, None]
    return (1 - t) * e[i] + t * e[i + 1] + w * (((1 - t) ** 3 - (1 - t)) * m[i] + (t ** 3 - t) * m[i + 1])


def shade(p, x, d, curve, pixel=1.0):
    """Brightness, 0 to 1. `curve(name)` gives a spline's values at the points; `pixel` is a pixel's size."""
    root = np.sqrt(p['outerRadius'] ** 2 + (p['outerSlope'] * d) ** 2)
    u = x - (p['outerVertex'] - p['outerRadius'] + root)
    across = np.sqrt(1 + (p['outerSlope'] ** 2 * d / root) ** 2)
    cover = np.clip(u / across / pixel + 0.5, 0, 1)
    u = np.maximum(u, 0)
    edge = np.exp(curve('edge') - (u / np.exp(curve('edgeWidth'))) ** np.exp(curve('edgeShape')))
    # The inner front starts softly: its curve is eased in at the vertex and its crest sharpens past it.
    s = np.maximum(x - p['innerVertex'] + p['innerRadius'], 0)
    q = s ** 2 - p['innerRadius'] ** 2
    e = d - np.sqrt((q + np.sqrt(q ** 2 + np.exp(2 * p['innerSoft']))) / 2) / p['innerSlope']
    soft = 14 / (1 + np.exp((x - p['innerVertex'] - 18) / 8))
    e = np.sign(e) * (np.sqrt(e ** 2 + soft ** 2) - soft)
    outside = np.exp(-(np.maximum(e, 0) / np.exp(curve('outWidth'))) ** np.exp(curve('outShape')))
    core = 1 / (1 + np.exp(-curve('core')))
    inside = core + (1 - core) * np.exp(-np.maximum(-e, 0) / np.exp(curve('inWidth')))
    v = edge + np.exp(curve('crest')) * np.where(e > 0, outside, inside)
    k = np.exp(p['knee'])
    return cover * v / (1 + v ** k) ** (1 / k)


def load(path):
    return {k: np.array(v) for k, v in json.load(open(path)).items()}


def render(p, width, height=None, box=(0, 0, 1024, 1024)):
    """The picture of `box`, a rectangle in the 1024 square, as floats.

    `p` may stretch the light where its fronts were reshaped: `along` the axis, `away` from it, and in the
    `band` behind the outer front. At 1 each, the light is the one Caustic.json was fitted to.
    """
    height = height or width
    along, away, band = (p.get(n, 1.0) for n in ('along', 'away', 'band'))
    xs = box[0] + (np.arange(width) + 0.5) * (box[2] - box[0]) / width - 0.5
    ds = np.abs(box[1] + (np.arange(height) + 0.5) * (box[3] - box[1]) / height - 0.5 - AXIS)
    kx, kd = p['outerVertex'] + (xs - p['outerVertex']) / along, ds / away
    tables = {n: ((spline(D, kd) @ p[n])[:, None] if k is D else (spline(X, kx) @ p[n])[None, :]) for n, k in CURVES}
    tables['edgeWidth'] = tables['edgeWidth'] + np.log(band)
    for n in ('outWidth', 'inWidth'):
        tables[n] = tables[n] + np.log(p.get('lobe', 1.0))
    v = shade(p, xs[None, :], ds[:, None], tables.get, (box[2] - box[0]) / width)
    # Past the last knots the light is gone; the splines end there, so the picture fades to nothing.
    fade = lambda t: 1 - np.clip(t, 0, 1) ** 2 * (3 - 2 * np.clip(t, 0, 1))
    return v * fade((kd[:, None] - 300) / 45) * fade((kx[None, :] - 620) / 100)
