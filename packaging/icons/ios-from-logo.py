#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Render logo-1024.png (the project's drill logo, an opaque square) into the
iOS app icons: packaging/ios/icon-1024.png and packaging/ios/icons/*.png.
Needs Pillow. iOS rounds the corners itself, so the files stay square."""
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
IOS_DIR = HERE.parent / "ios"
LOGO = HERE / "logo-1024.png"
ICONS = [
    ("AppIcon60x60@2x", 120),
    ("AppIcon60x60@3x", 180),
    ("AppIcon76x76@2x", 152),
    ("AppIcon83.5x83.5@2x", 167),
]


def main():
    logo = Image.open(LOGO).convert("RGB")
    (IOS_DIR / "icons").mkdir(parents=True, exist_ok=True)
    for name, size in ICONS:
        logo.resize((size, size), Image.LANCZOS).save(IOS_DIR / "icons" / f"{name}.png")
    logo.save(IOS_DIR / "icon-1024.png")
    print("wrote packaging/ios/icons and icon-1024.png")


if __name__ == "__main__":
    main()
