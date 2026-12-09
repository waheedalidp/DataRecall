"""Regenerate the synthetic pixel patterns using Pillow. Nothing is read from disk."""

from pathlib import Path
from random import Random

from PIL import Image, ImageDraw


def pattern(seed):
    generator = Random(seed)
    image = Image.new("RGB", (128, 96))
    draw = ImageDraw.Draw(image)
    for y in range(0, 96, 12):
        for x in range(0, 128, 16):
            level = generator.randrange(24, 230)
            draw.rectangle((x, y, x + 15, y + 11), fill=(level, level, level))
    return image


def main():
    folder = Path(__file__).with_name("fixtures")
    folder.mkdir(exist_ok=True)
    reference = pattern(941)
    reference.save(folder / "reference.png")
    reference.resize((256, 192), Image.Resampling.NEAREST).save(folder / "resized.png")
    reference.save(folder / "compressed.jpg", quality=42, subsampling=0)
    orientation = Image.Exif()
    orientation[274] = 6
    reference.save(folder / "orientation-tagged.jpg", quality=42, subsampling=0, exif=orientation)
    pattern(814).save(folder / "unrelated.png")
    Image.new("RGB", (64, 64), (100, 100, 100)).save(folder / "solid.png")


if __name__ == "__main__":
    main()
