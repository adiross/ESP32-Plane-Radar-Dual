#!/usr/bin/env python3
"""Build the background map shown behind the radar.

Downloads OpenStreetMap data for a region, reduces it to a few classes (city,
airport, water, roads) and writes a small file for the board's unused "spiffs"
partition at 0x310000. The app works without it; the radar is then just black.

  pip install pillow
  python scripts/build_map.py --lat 51.47 --lon -0.45 --out area.map
  esptool --chip auto write-flash 0x310000 area.map

--lat/--lon is the middle of the region and is sent to the map server: use a
nearby landmark, not your home. The radar can sit anywhere in the region as long
as its range stays inside. The file shows where you live roughly, so keep it out
of public repositories.

Map data (c) OpenStreetMap contributors, ODbL 1.0: openstreetmap.org/copyright
"""
import argparse
import json
import math
import os
import struct
import urllib.parse
import urllib.request

from PIL import Image, ImageChops, ImageDraw, ImageFilter

# Must match kRangePresets, kGridOuterRadius and kKmPerDeg in the firmware.
RING3_KM = (5, 10, 15, 25)
GRID_RADIUS_PX = 107
KM_PER_DEG = 111.0
PARTITION_BYTES = 0xE0000

LAND, CITY, AIRPORT, WATER, ROAD, HIGHWAY = range(6)
PREVIEW = {LAND: (0, 0, 0), CITY: (36, 36, 0), AIRPORT: (73, 36, 85),
           WATER: (0, 36, 85), ROAD: (36, 36, 85), HIGHWAY: (73, 73, 85)}

LANDUSE = "^(residential|commercial|industrial|retail)$"
QUERIES = {
    "roads": 'way[highway~"^(motorway|trunk|primary)$"];',
    "airport": "(way[aeroway=aerodrome][iata];relation[aeroway=aerodrome][iata];);",
    "water": "(way[natural=water](if:length()>1500);relation[natural=water];"
             "way[waterway=riverbank];relation[waterway=riverbank];"
             "way[waterway=river];);",
    "urban": f'(way[landuse~"{LANDUSE}"];relation[landuse~"{LANDUSE}"];);',
}


def fetch(name, bbox, cache):
    path = os.path.join(cache, name + ".json")
    if not os.path.exists(path):
        print("downloading", name)
        query = f"[out:json][timeout:90][bbox:{bbox}];{QUERIES[name]}out geom;"
        request = urllib.request.Request(
            "https://overpass-api.de/api/interpreter",
            urllib.parse.urlencode({"data": query}).encode(),
            {"User-Agent": "map-builder/1.0"})
        with urllib.request.urlopen(request, timeout=120) as response:
            data = response.read()
        json.loads(data)
        with open(path, "wb") as f:
            f.write(data)
    with open(path, encoding="utf-8") as f:
        return json.load(f)["elements"]


def join_rings(ways):
    """Join a relation's open ways end to end into closed rings."""
    rings, ways = [], [list(w) for w in ways if len(w) > 1]
    while ways:
        ring = ways.pop()
        grown = True
        while ring[0] != ring[-1] and grown:
            grown = False
            for i, way in enumerate(ways):
                if way[0] == ring[-1]:
                    ring += way[1:]
                elif way[-1] == ring[-1]:
                    ring += way[-2::-1]
                else:
                    continue
                ways.pop(i)
                grown = True
                break
        if len(ring) > 3:
            rings.append(ring)
    return rings


class Level:
    def __init__(self, lat, lon, size_km, m_per_px):
        self.m_per_px = m_per_px
        self.size = int(size_km * 1000 / m_per_px)
        self.lat, self.lon = lat, lon
        self.px_lat = KM_PER_DEG * 1000 / m_per_px
        self.px_lon = self.px_lat * math.cos(math.radians(lat))

    def xy(self, points):
        half = self.size / 2
        return [((lon - self.lon) * self.px_lon + half,
                 half - (lat - self.lat) * self.px_lat) for lat, lon in points]

    def mask(self):
        return Image.new("L", (self.size, self.size), 0)


def geometry(points):
    return [(p["lat"], p["lon"]) for p in points if p]


def draw_areas(level, elements):
    mask = level.mask()
    draw = ImageDraw.Draw(mask)
    for e in elements:
        if e["type"] == "way":
            points = geometry(e["geometry"])
            if len(points) > 3 and points[0] == points[-1]:
                draw.polygon(level.xy(points), fill=255)
            continue
        members = [m for m in e["members"] if m["type"] == "way" and "geometry" in m]
        inner = [geometry(m["geometry"]) for m in members if m["role"] == "inner"]
        outer = [geometry(m["geometry"]) for m in members if m["role"] != "inner"]
        shape = level.mask() if inner else mask
        shape_draw = ImageDraw.Draw(shape)
        for ring in join_rings(outer):
            shape_draw.polygon(level.xy(ring), fill=255)
        for ring in join_rings(inner):
            shape_draw.polygon(level.xy(ring), fill=0)
        if inner:
            mask = ImageChops.lighter(mask, shape)
            draw = ImageDraw.Draw(mask)
    return mask


def draw_lines(level, elements, wanted, width):
    mask = level.mask()
    draw = ImageDraw.Draw(mask)
    for e in elements:
        if e["type"] == "way" and wanted(e.get("tags", {})):
            draw.line(level.xy(geometry(e["geometry"])), fill=255, width=width)
    return mask


def shrink(mask, size):
    small = mask.resize((size, size), Image.BOX)
    return small.point(lambda v: 255 if v >= 110 else 0)


def encode(image):
    """Rows of runs: one byte each, class in the top 3 bits, length in the low 5."""
    width, height = image.size
    data, rows, offsets = image.tobytes(), bytearray(), [0]
    for y in range(height):
        row = data[y * width:(y + 1) * width]
        x = 0
        while x < width:
            run = 1
            while run < 31 and x + run < width and row[x + run] == row[x]:
                run += 1
            rows.append(row[x] << 5 | run)
            x += run
        offsets.append(len(rows))
    return offsets, rows


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--lat", type=float, required=True)
    ap.add_argument("--lon", type=float, required=True)
    ap.add_argument("--size-km", type=float, default=100)
    ap.add_argument("--cache", default="map-cache")
    ap.add_argument("--out", default="area.map")
    ap.add_argument("--preview", help="also write a PNG of every range")
    args = ap.parse_args()

    os.makedirs(args.cache, exist_ok=True)
    half_lat = args.size_km / 2 / KM_PER_DEG
    half_lon = half_lat / math.cos(math.radians(args.lat))
    bbox = (f"{args.lat - half_lat:.2f},{args.lon - half_lon:.2f},"
            f"{args.lat + half_lat:.2f},{args.lon + half_lon:.2f}")
    osm = {name: fetch(name, bbox, args.cache) for name in QUERIES}

    levels = [Level(args.lat, args.lon, args.size_km,
                    ring3 * 4 / 3 * 1000 / GRID_RADIUS_PX) for ring3 in RING3_KM]
    fine = levels[0]
    water = draw_areas(fine, osm["water"])
    airport = draw_areas(fine, osm["airport"])
    urban = draw_areas(fine, osm["urban"])

    images = []
    for level in levels:
        image = level.mask()
        # Blur and threshold: merges city blocks into one area and drops specks.
        blur = max(5, 2.5 * level.m_per_px / fine.m_per_px)
        city = urban.filter(ImageFilter.GaussianBlur(blur))
        city = city.point(lambda v: 255 if v >= 105 else 0)
        # Narrow rivers are clutter when zoomed out; wide ones are areas anyway.
        rivers = osm["water"] if level.m_per_px < 150 else []
        for mask, kind in (
                (shrink(city, level.size), CITY),
                (shrink(airport, level.size), AIRPORT),
                (shrink(water, level.size), WATER),
                (draw_lines(level, rivers,
                            lambda t: t.get("waterway") == "river", 1), WATER),
                (draw_lines(level, osm["roads"],
                            lambda t: t["highway"] == "primary", 1), ROAD),
                (draw_lines(level, osm["roads"],
                            lambda t: t["highway"] != "primary", 2), HIGHWAY)):
            image.paste(kind, mask=mask)
        images.append(image)

    header = struct.calcsize("<8sffI") + len(levels) * struct.calcsize("<fIII")
    table, body = b"", bytearray()
    for level, image in zip(levels, images):
        offsets, rows = encode(image)
        start = header + len(body)
        table += struct.pack("<fIII", level.m_per_px, *image.size, start)
        first = start + 4 * len(offsets)
        body += struct.pack(f"<{len(offsets)}I", *(first + o for o in offsets)) + rows
        body += b"\0" * (-len(body) % 4)
    out = struct.pack("<8sffI", b"PRMAP01", args.lat, args.lon, len(levels)) + table + body
    if len(out) > PARTITION_BYTES:
        raise SystemExit(f"map is {len(out)} bytes, over {PARTITION_BYTES}: use --size-km")
    with open(args.out, "wb") as f:
        f.write(out)
    print(args.out, len(out), "bytes of", PARTITION_BYTES)

    if args.preview:
        sheet = Image.new("RGB", (250 * len(images), 240), (96, 96, 96))
        disc = Image.new("L", (240, 240), 0)
        ImageDraw.Draw(disc).ellipse((0, 0, 239, 239), fill=255)
        palette = sum((list(PREVIEW[i]) for i in range(6)), [])
        for i, image in enumerate(images):
            c = image.size[0] // 2
            tile = image.crop((c - 120, c - 120, c + 120, c + 120)).convert("P")
            tile.putpalette(palette + [0] * (768 - len(palette)))
            sheet.paste(tile.convert("RGB"), (250 * i, 0), disc)
        sheet.save(args.preview)


if __name__ == "__main__":
    main()
