"""Bake Natural Earth 110m Admin 0 countries into the Globetrotter mesh.
Run from the repo root with the downloaded ZIP and the path to
flag-icons 7.3.2 flags/4x3. Requires pyshp 2.3, mapbox-earcut,
numpy, Babel, resvg-py and Pillow (generation only).
"""
import io
import itertools
from pathlib import Path
import sys

from babel import Locale
import mapbox_earcut
import numpy as np
import shapefile
import resvg_py
from PIL import Image

languages = "en pl de fr es it pt nl sv da nb fi cs hr hu el ru uk tr ja zh ko".split()
names = [Locale.parse(lang).territories for lang in languages]
extras = {
    "GB": ["Wielka Brytania", "UK", "Great Britain", "Anglia", "England"],
    "US": ["USA", "U.S.A.", "Stany Zjednoczone Ameryki"],
    "ZA": ["RPA", "Republika Południowej Afryki"],
    "CZ": ["Czech Republic", "Republika Czeska"],
    "TR": ["Turkey"], "NL": ["Holland", "Holandia"],
}
points, faces, places = [], [], []
aliases = {}
flags = []
stripes = []


def place(code, longitude, latitude, labels):
    index = len(places)
    flags.append(len(stripes))
    path = Path(sys.argv[2]) / (code.lower() + ".svg")
    if path.exists():
        png = resvg_py.svg_to_bytes(svg_path=str(path), width=160, height=120)
        flag = Image.open(io.BytesIO(png)).convert("RGB").resize((40, 30))
        flag = flag.quantize(12, dither=Image.Dither.NONE).convert("RGB")
        for y in range(flag.height):
            x = 0
            for color, pixels in itertools.groupby(flag.getpixel((i, y)) for i in range(flag.width)):
                length = len(list(pixels))
                stripes.append("%d %d %d %d %d %d" % (x, y, length, *color))
                x += length
    places.append("%s %.2f %.2f" % (code, longitude, latitude))
    for label in labels + [code] + extras.get(code, []) + [d.get(code) for d in names]:
        if not label or label == "-99":
            continue
        for key in (label, label.lower(), label.upper()):
            aliases.setdefault(key, index)


with shapefile.Reader(sys.argv[1]) as reader:
    for item in reader.iterShapeRecords():
        shape, row = item.shape, item.record
        code = row.ISO_A2_EH
        if code == "-99":
            code = row.ADM0_A3
        place(code, row.LABEL_X, row.LABEL_Y, [row.ADMIN, row.NAME] +
              [row.as_dict().get("NAME_" + lang.upper()) for lang in languages])
        geom = shape.__geo_interface__
        polys = geom["coordinates"]
        for polygon in [polys] if geom["type"] == "Polygon" else polys:
            vertices = np.array([p for ring in polygon for p in ring])
            ends = np.cumsum(list(map(len, polygon)), dtype=np.uint32)
            triangles = mapbox_earcut.triangulate_float64(vertices, ends)
            for a, b, c in triangles.reshape(-1, 3):
                faces.append("%d %d %d %d" % (len(points)+int(a), len(points)+int(b),
                                                len(points)+int(c), len(places)-1))
            points.extend("%d %d" % (round(x*100), round(y*100)) for x, y in vertices)
place("SG", 103.82, 1.35, ["Singapore"])
flags.append(len(stripes))
assert len(points) < 65536 and len(places) < 256
assert len(set(placestring.split(" ", 1)[1] for placestring in places)) > 170
with Path("mods/classic-rounds/globe.txt").open("w", encoding="utf-8", newline="\n") as out:
    for array in (places, points, faces, flags, stripes):
        print(len(array), file=out)
        for row in array:
            print(row, file=out)
    print(len(aliases), file=out)
    for name, index in sorted(aliases.items()):
        print(name, index, file=out)
