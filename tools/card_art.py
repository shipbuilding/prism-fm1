# The hub's card picture: the start screen's crystal, its seven rays and the engines' waveforms, 480 x 480.
#   pip install cairocffi; python3 card_art.py docs/card.png
import cairocffi as cairo, math, sys

S = 240
SC = 2  # preview scale
E = [("WAVE", (90, 200, 255)), ("SUPER", (255, 110, 190)), ("VA", (255, 170, 60)), ("FM", (130, 255, 140)),
     ("ADD", (190, 150, 255)), ("CHIP", (230, 255, 90)), ("CHIPARP", (90, 255, 220))]
BG = (8, 10, 24)


def c(rgb, a=1.0):
    return (rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, a)


def surface():
    s = cairo.ImageSurface(cairo.FORMAT_RGB24, S * SC, S * SC)
    g = cairo.Context(s)
    g.scale(SC, SC)
    g.set_source_rgb(*[v / 255 for v in BG])
    g.paint()
    return s, g


def text(g, s, x, y, size, rgb, bold=True, center=True, spacing=0):
    g.select_font_face("DejaVu Sans Mono", cairo.FONT_SLANT_NORMAL,
                       cairo.FONT_WEIGHT_BOLD if bold else cairo.FONT_WEIGHT_NORMAL)
    g.set_font_size(size)
    w = sum(g.text_extents(ch)[4] for ch in s) + spacing * (len(s) - 1)
    cx = x - w / 2 if center else x
    g.set_source_rgba(*c(rgb))
    for ch in s:
        g.move_to(cx, y)
        g.show_text(ch)
        cx += g.text_extents(ch)[4] + spacing



PIX = {
 "P": ["11110","10001","10001","11110","10000","10000","10000"],
 "R": ["11110","10001","10001","11110","10100","10010","10001"],
 "I": ["11111","00100","00100","00100","00100","00100","11111"],
 "S": ["01111","10000","10000","01110","00001","00001","11110"],
 "M": ["10001","11011","10101","10101","10001","10001","10001"],
}


def pixtext(g, word, cx, top, k, rgb=(255, 255, 255), shadow=(40, 46, 110)):
    cols = len(word) * 5 + (len(word) - 1)
    x0 = round(cx - cols * k / 2)
    for dx, dy, col in ((k, k, shadow), (0, 0, rgb)):
        g.set_source_rgba(*c(col))
        for li, ch in enumerate(word):
            for r, row in enumerate(PIX[ch]):
                for q, bit in enumerate(row):
                    if bit == "1":
                        g.rectangle(x0 + (li * 6 + q) * k + dx, top + r * k + dy, k, k)
        g.fill()

PIXS = {
 "o": ["0000","0000","0110","1001","1001","1001","0110"],
 "a": ["0000","0000","0110","0001","0111","1001","0111"],
 "s": ["0000","0000","0111","1000","0110","0001","1110"],
 "i": ["010","000","110","010","010","010","111"],
 "n": ["0000","0000","1110","1001","1001","1001","1001"],
 "t": ["0100","0100","1110","0100","0100","0100","0011"],
 "r": ["0000","0000","1011","1100","1000","1000","1000"],
 "u": ["0000","0000","1001","1001","1001","1001","0111"],
 "m": ["00000","00000","11110","10101","10101","10101","10101"],
 "e": ["0000","0000","0110","1001","1111","1000","0111"],
 " ": ["0000","0000","0000","0000","0000","0000","0000"],
}


def pixsmall(g, word, cx, top, k, rgb=(150, 160, 190), shadow=(30, 34, 70)):
    widths = [len(PIXS[ch][0]) for ch in word]
    cols = sum(widths) + len(word) - 1
    x0 = round(cx - cols * k / 2)
    for dx, dy, col in ((k / 2, k / 2, shadow), (0, 0, rgb)):
        g.set_source_rgba(*c(col))
        x = x0
        for ch, w in zip(word, widths):
            for r, row in enumerate(PIXS[ch]):
                for q, bit in enumerate(row):
                    if bit == "1":
                        g.rectangle(x + q * k + dx, top + r * k + dy, k, k)
            x += (w + 1) * k
        g.fill()


def gem(g, cx, cy, r):
    # faceted crystal: a hexagon split into facets, lit from the top
    pts = [(cx + r * math.cos(math.radians(a)), cy + r * 0.9 * math.sin(math.radians(a))) for a in range(-90, 270, 60)]
    shades = [0.95, 0.75, 0.45, 0.30, 0.50, 0.80]
    for i in range(6):
        p, q = pts[i], pts[(i + 1) % 6]
        g.move_to(cx, cy); g.line_to(*p); g.line_to(*q); g.close_path()
        v = shades[i]
        g.set_source_rgba(0.55 * v + 0.1, 0.65 * v + 0.12, 0.9 * v + 0.1, 1)
        g.fill_preserve()
        g.set_source_rgba(1, 1, 1, 0.55); g.set_line_width(0.8); g.stroke()


def glow_line(g, x0, y0, x1, y1, rgb, w=1.6):
    for lw, a in ((w * 4, 0.12), (w * 2.2, 0.25), (w, 1.0)):
        g.set_source_rgba(*c(rgb, a)); g.set_line_width(lw)
        g.move_to(x0, y0); g.line_to(x1, y1); g.stroke()


def wave_glyph(g, i, cx, cy, w, h, rgb):
    g.set_source_rgba(*c(rgb)); g.set_line_width(1.4)
    n = 40
    for k in range(n + 1):
        t = k / n
        ph = t * 2
        if i == 0:   y = math.sin(ph * 2 * math.pi) * 0.7 + 0.3 * math.sin(ph * 6 * math.pi)  # wavetable
        elif i == 1: y = sum(((ph * f) % 1) * 2 - 1 for f in (1, 1.03, 0.97)) / 3        # supersaw
        elif i == 2: y = 1 if (ph % 1) < 0.35 else -1                                     # pulse
        elif i == 3: y = math.sin(2 * math.pi * ph + 1.4 * math.sin(2 * math.pi * ph))    # FM
        elif i == 4: y = sum(math.sin(2 * math.pi * ph * k2) / k2 for k2 in (1, 2, 3, 5)) * 0.6  # additive
        elif i == 5: y = round((abs((ph % 1) * 2 - 1) * 2 - 1) * 3) / 3                   # stepped triangle
        else:        y = [1, -0.3, 0.5, -1][int(ph * 4) % 4]                              # chip arp
        x = cx - w / 2 + t * w
        yy = cy - y * h / 2
        (g.move_to if k == 0 else g.line_to)(x, yy)
    g.stroke()


def save(s, name):
    s.write_to_png(name)


# B: crystal in the middle, rays out to a ring of the seven engines' waveforms
def mock_b():
    s, g = surface()
    cx, cy, R = 120, 94, 76
    for i, (nm, rgb) in enumerate(E):
        a = math.radians(-90 + i * 360 / 7)
        glow_line(g, cx, cy, cx + (R - 16) * math.cos(a), cy + (R - 16) * math.sin(a), rgb, 1.3)
    gem(g, cx, cy, 38)
    for i, (nm, rgb) in enumerate(E):
        a = math.radians(-90 + i * 360 / 7)
        wave_glyph(g, i, cx + R * math.cos(a), cy + R * math.sin(a), 26, 14, rgb)
    pixtext(g, "PRISM", 120, 186, 4)
    pixsmall(g, "oasi instruments", 120, 222, 2)
    save(s, sys.argv[1] if len(sys.argv) > 1 else "card.png")



mock_b()
