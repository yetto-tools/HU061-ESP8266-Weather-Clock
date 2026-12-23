"""Simula en el PC las pantallas OLED de 128x64 y genera vista-previa.png.

Uso, desde la carpeta del proyecto (tras compilar una vez, para tener las fuentes):
    python tools/vista_previa.py

Usa las mismas fuentes que el reloj, pero el dibujo está repetido aquí:
si cambias drawScreen() en main.cpp, cambia también este archivo.
Los datos de ejemplo están al final, en SCREENS.
"""
import re
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIRMWARE = ROOT / "firmware"


def load_font(path, name):
    source = path.read_text(encoding="utf-8", errors="replace")
    body = re.search(name + r"\[\][^{]*\{(.*?)\};", source, re.S).group(1)
    return [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", re.sub(r"//[^\n]*", "", body))]


arial = next(FIRMWARE.glob(".pio/libdeps/*/*/src/OLEDDisplayFonts.h"), None)
if arial is None:
    raise SystemExit("Compila primero: python -m platformio run -d firmware -e esp01_1m")
FONTS = {n: load_font(arial, f"ArialMT_Plain_{n}") for n in (10, 16, 24)}
FONTS.update({f"icon{n}": load_font(FIRMWARE / "src/meteocons.h", f"Meteocons_Plain_{n}") for n in (21, 36)})


class Screen:
    def __init__(self):
        self.pixels = [[0] * 128 for _ in range(64)]

    def pixel(self, x, y):
        if 0 <= x < 128 and 0 <= y < 64:
            self.pixels[y][x] = 1

    def rect(self, x, y, w, h):
        for i in range(w):
            for j in range(h):
                self.pixel(x + i, y + j)

    def text(self, x, y, text, font=10, align="center"):
        data = FONTS[font]
        height, first, count = data[1], data[2], data[3]
        chars = [c - first for c in text.encode("latin-1")]
        width = sum(data[4 + c * 4 + 3] for c in chars)
        x -= {"left": 0, "center": width // 2, "right": width}[align]
        rows = (height + 7) // 8
        for c in chars:
            high, low, size, advance = data[4 + c * 4:8 + c * 4]
            if (high, low) != (255, 255):
                start = 4 + count * 4 + high * 256 + low
                for i, byte in enumerate(data[start:start + size]):
                    for bit in range(8):
                        if byte >> bit & 1:
                            self.pixel(x + i // rows, y + (i % rows) * 8 + bit)
            x += advance


def footer(s, page, left, place="Guatemala"):
    s.rect(0, 52, 128, 1)
    s.text(1, 54, left, align="left")
    s.text(127, 54, place, align="right")
    for i in range(3):
        if i == page:
            s.rect(58 + i * 5, 59, 3, 3)
        else:
            s.pixel(59 + i * 5, 60)


def clock(date, time, temp):
    s = Screen()
    s.text(64, 5, date, 16)
    s.text(64, 22, time, 24)
    footer(s, 0, temp)
    return s


def now(icon, temp, detail, status, tomorrow, tomorrow_icon, tomorrow_range):
    s = Screen()
    s.text(18, 0, icon, "icon36")
    s.text(38, 0, temp, 24, "left")
    s.text(38, 26, detail, align="left")
    s.text(0, 38, status, align="left")
    s.rect(93, 2, 1, 46)
    s.text(111, 0, tomorrow)
    s.text(111, 12, tomorrow_icon, "icon21")
    s.text(111, 36, tomorrow_range)
    footer(s, 1, "22:05")
    return s


def forecast(days):
    s = Screen()
    for i, (date, icon, temps) in enumerate(days):
        x = 20 + i * 44
        s.text(x, 0, date)
        s.text(x, 12, icon, "icon21")
        s.text(x, 34, temps)
    footer(s, 2, "22:05")
    return s


def save_png(screens, path, scale=5, gap=16):
    columns, rows = 2, (len(screens) + 1) // 2
    w, h = 128 * scale, 64 * scale
    width, height = columns * w + (columns + 1) * gap, rows * h + (rows + 1) * gap
    image = [bytearray([90]) * width for _ in range(height)]
    for n, screen in enumerate(screens):
        left, top = gap + n % columns * (w + gap), gap + n // columns * (h + gap)
        for y in range(h):
            image[top + y][left:left + w] = bytes(235 if screen.pixels[y // scale][x // scale] else 0 for x in range(w))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(b"".join(b"\0" + bytes(row) for row in image)))
                     + chunk(b"IEND", b""))


# Iconos Meteocons: B sol, C luna, N parcial, Y nublado, R lluvia, P tormenta.
SCREENS = [
    clock("22/12/2026  mar", "22:05:09", "18°C"),
    now("C", "18°C", "17° | 89%", "Despejado | 3km/h", "mié", "B", "16|25"),
    now("N", "18°C", "17° | 89%", "Nublado | 12km/h", "mié", "R", "16|25"),
    now("P", "18°C", "17° | 89%", "Tormenta | 20km/h", "mié", "Y", "16|25"),
    forecast([("22/12", "N", "16|25"), ("23/12", "B", "15|26"), ("24/12", "R", "16|22")]),
]

if __name__ == "__main__":
    output = ROOT / "vista-previa.png"
    save_png(SCREENS, output)
    print(output)
