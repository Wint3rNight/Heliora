"""DDS textures to PNG for the engine, which reads images with stb_image (no DDS).

    python3 -I tools/dds_to_png.py <folder of .dds> <output folder> [largest side, default 1024]

Each texture is capped at the largest side (the engine uploads RGBA8, so a
2048 map costs 21 MB of VRAM with its mips, a 1024 one 5 MB). Maps named
*_Normal are DirectX normal maps: BC5 keeps only red and green, so blue is
rebuilt as sqrt(1 - x^2 - y^2), and green is flipped for the engine's OpenGL
convention. Everything else is copied as it is (colour with opacity in alpha,
or packed occlusion, roughness and metalness). TGAs are copied untouched:
stb_image reads them. Needs Pillow and numpy.
"""

import os
import shutil
import sys

import numpy
from PIL import Image


def convert_normal(image):
    rgba = numpy.asarray(image.convert("RGBA"), dtype=numpy.float32) / 127.5 - 1.0
    x, y = rgba[..., 0], rgba[..., 1]
    z = numpy.sqrt(numpy.clip(1.0 - x * x - y * y, 0.0, 1.0))
    out = numpy.stack([x, -y, z], axis=-1)
    return Image.fromarray(numpy.clip(numpy.round((out + 1.0) * 127.5), 0, 255).astype(numpy.uint8), "RGB")


def main():
    source, target = sys.argv[1], sys.argv[2]
    largest = int(sys.argv[3]) if len(sys.argv) > 3 else 1024
    os.makedirs(target, exist_ok=True)
    names = sorted(os.listdir(source))
    done = 0
    for name in names:
        path = os.path.join(source, name)
        stem, ext = os.path.splitext(name)
        if ext.lower() == ".tga":
            shutil.copyfile(path, os.path.join(target, name))
            continue
        if ext.lower() != ".dds":
            continue
        out = os.path.join(target, stem + ".png")
        if os.path.exists(out):
            continue
        image = Image.open(path)
        image.load()
        if max(image.size) > largest:
            scale = largest / max(image.size)
            image = image.resize((max(1, round(image.size[0] * scale)), max(1, round(image.size[1] * scale))),
                                 Image.Resampling.BOX)
        if stem.lower().endswith("_normal"):
            image = convert_normal(image)
        elif image.mode not in ("RGB", "RGBA"):
            image = image.convert("RGBA")
        image.save(out, compress_level=1)
        done += 1
        if done % 50 == 0:
            print(f"{done} converted", flush=True)
    print(f"{done} converted into {target}")


if __name__ == "__main__":
    main()
