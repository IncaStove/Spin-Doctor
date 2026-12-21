# SPDX-License-Identifier: GPL-2.0-or-later
"""Package the existing Spin Doctor dial as app icons (requires Pillow)."""
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageFilter


ROOT = Path(__file__).resolve().parents[1]
RESAMPLE = Image.Resampling.LANCZOS


def dial():
    artwork = Image.open(ROOT/"assets/spin_art.png").convert("RGBA")
    # Remove only the black connected backdrop. Keep dark areas inside the dial.
    mask = artwork.getchannel("R").point(lambda value: 255 if value >= 24 else 0)
    ImageDraw.floodfill(mask,(0,0),128)
    mask = mask.point(lambda value: 0 if value == 128 else 255)
    # Limit retouching to the two machined peg faces. This sprite has no pixels
    # outside their circles, so it cannot alter the clock face or its hardware.
    with Image.open(ROOT/"assets/icon_peg_faces.png") as faces:
        artwork.alpha_composite(faces.crop((0,0,104,104)),(386,330))
        artwork.alpha_composite(faces.crop((104,0,208,104)),(776,733))
    artwork.putalpha(mask)
    bounds = mask.getbbox()
    return artwork.crop(bounds), bounds


def fitted(image, width, height):
    image = image.copy()
    image.thumbnail((width,height),RESAMPLE)
    layer = Image.new("RGBA",(width,height))
    offset = ((width-image.width)//2,(height-image.height)//2)
    layer.paste(image,offset)
    return layer


def monochrome(artwork, bounds):
    # The launcher uses only alpha on Android's themed icons. Keep the original
    # outline and the positions of the dial's turning hand and two pegs.
    x, y, _, _ = bounds
    alpha = artwork.getchannel("A")
    outline = ImageChops.subtract(alpha,alpha.filter(ImageFilter.MinFilter(25))).point(
        lambda value: 255 if value else 0
    )
    # Extend the ring inwards so it survives the launcher mask and small sizes.
    inset = outline.filter(ImageFilter.MaxFilter(19))
    draw = ImageDraw.Draw(inset)
    start, end = (423-x,787-y),(764-x,478-y)
    draw.line((start,end),fill=255,width=54)
    for cx, cy, r in ((438,382,44),(828,786,42),(423,787,42),(764,478,27)):
        draw.ellipse((cx-x-r,cy-y-r,cx-x+r,cy-y+r),fill=255)
    foreground = Image.new("RGBA",artwork.size,"white")
    foreground.putalpha(ImageChops.multiply(inset,alpha))
    return foreground


def android_layer(image):
    layer = Image.new("RGBA",(432,432))
    # The dial is 62 dp high inside Android's 108 dp adaptive-icon layer.
    layer.paste(fitted(image,248,248),(92,92))
    return layer


def main():
    artwork, bounds = dial()
    sizes = (16,20,24,32,40,48,64,96,128,256)
    frames = []
    for size in sizes:
        side = round(size*.92)
        icon = Image.new("RGBA",(size,size))
        icon.paste(fitted(artwork,side,side),((size-side)//2,(size-side)//2))
        frames.append(icon)
    frames[-1].save(ROOT/"assets/spin_dial.ico",sizes=[frame.size for frame in frames],append_images=frames[:-1])

    destination = ROOT/"android-personal/app/res/drawable-nodpi"
    destination.mkdir(exist_ok=True)
    android_layer(artwork).save(destination/"spin_dial.png",optimize=True)
    android_layer(monochrome(artwork,bounds)).save(destination/"spin_dial_mono.png",optimize=True)


if __name__ == "__main__":
    main()
