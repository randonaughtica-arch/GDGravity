"""Draws the output of the demo program as a GIF: demo | python3 tools/render_demo.py out.gif"""
import json
import math
import sys

from PIL import Image, ImageDraw

WIDTH, HEIGHT, SCALE, AA = 640, 400, 1.0, 2
COLORS = ["#ffcf33", "#4fd1ff", "#ff6fae", "#7dff8a", "#ff9a4d", "#b58cff"]


def screen(x, y):
    return ((x + 40) * SCALE * AA, (HEIGHT - 30 - (y - 90) * SCALE) * AA)


def outline(thing, x, y, turned):
    w, h = thing["w"] / 2, thing["h"] / 2
    if thing["kind"] == 1:
        points = [(-w, -h), (w, -h), (w, h)]
    elif thing["kind"] == 2:
        points = [(w * math.cos(a / 16 * math.pi), h * math.sin(a / 16 * math.pi)) for a in range(32)]
    else:
        points = [(-w, -h), (w, -h), (w, h), (-w, h)]
    if thing["fx"]:
        points = [(-px, py) for px, py in points]
    a = -math.radians(thing["r"] + turned)
    return [screen(x + px * math.cos(a) - py * math.sin(a), y + px * math.sin(a) + py * math.cos(a)) for px, py in points]


scene = json.load(sys.stdin)
things, tracks = scene["things"], scene["tracks"]
moving = {m["thing"] for t in tracks for m in t["members"]}
frames = []
for i in range(len(tracks[0]["members"][0]["poses"])):
    image = Image.new("RGB", (WIDTH * AA, HEIGHT * AA), "#16204a")
    draw = ImageDraw.Draw(image)
    draw.rectangle([0, screen(0, 90)[1], WIDTH * AA, HEIGHT * AA], fill="#0c1230")
    draw.line([(0, screen(0, 90)[1]), (WIDTH * AA, screen(0, 90)[1])], fill="white", width=AA)
    for n, thing in enumerate(things):
        if n not in moving:
            fill = "#ffe14d" if thing["role"] == 2 else "#2c3b7d"
            draw.polygon(outline(thing, thing["x"], thing["y"], 0), fill=fill, outline="#8fa2ff", width=AA)
    for n, track in enumerate(tracks):
        color = COLORS[n % len(COLORS)]
        for x, y in track["keys"]:
            px, py = screen(x, y)
            draw.ellipse([px - 2 * AA, py - 2 * AA, px + 2 * AA, py + 2 * AA], fill=color)
    for n, track in enumerate(tracks):
        for member in track["members"]:
            x, y, r = member["poses"][i]
            thing = things[member["thing"]]
            draw.polygon(outline(thing, x, y, r), fill=COLORS[n % len(COLORS)], outline="black", width=2 * AA)
            a = -math.radians(r)
            draw.line([screen(x, y), screen(x + 12 * math.cos(a), y + 12 * math.sin(a))], fill="black", width=2 * AA)
    frames.append(image.resize((WIDTH, HEIGHT), Image.LANCZOS).quantize(64))
frames[0].save(sys.argv[1], save_all=True, append_images=frames[1:], duration=40, loop=0, optimize=True)
