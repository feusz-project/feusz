#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make feusz.ico, the icon in the Windows programs, from feusz.svg.

    python tools/packaging/make_icon.py

Run it after the SVG has changed, and commit the result. It needs PySide6.
"""

import pathlib
import struct

from PySide6.QtCore import QBuffer, QByteArray, QIODevice
from PySide6.QtGui import QImage, QPainter
from PySide6.QtSvg import QSvgRenderer

FOLDER = pathlib.Path(__file__).resolve().parents[2] / "src" / "app" / "appicon"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def png(renderer, size):
    image = QImage(size, size, QImage.Format.Format_ARGB32)
    image.fill(0)
    painter = QPainter(image)
    renderer.render(painter)
    painter.end()
    data = QByteArray()
    buffer = QBuffer(data)
    buffer.open(QIODevice.OpenModeFlag.WriteOnly)
    image.save(buffer, "PNG")
    return bytes(data)


def main():
    renderer = QSvgRenderer(str(FOLDER / "feusz.svg"))
    assert renderer.isValid()
    images = [png(renderer, size) for size in SIZES]
    out = struct.pack("<HHH", 0, 1, len(images))
    at = len(out) + 16 * len(images)
    for size, data in zip(SIZES, images):
        # (256 is written as 0)
        out += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), at)
        at += len(data)
    (FOLDER / "feusz.ico").write_bytes(out + b"".join(images))


if __name__ == "__main__":
    main()
