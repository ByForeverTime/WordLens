"""Generate WordLens app icon (.ico + .png preview).

White rounded-square background with a stylized black serif "W" (Georgia Bold).
Run: python tools/generate_icon.py
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "assets"
ICO_OUT = ROOT / "src" / "platform" / "win" / "wordlens.ico"
PNG_OUT = ASSETS / "wordlens-icon.png"

FONT_PATH = Path("C:/Windows/Fonts/georgiab.ttf")
FONT_FALLBACK = Path("C:/Windows/Fonts/timesbd.ttf")
SIZES = [16, 24, 32, 48, 64, 128, 256]
SS = 4  # supersampling factor


def render(size: int) -> Image.Image:
    n = size * SS
    tile = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    draw = ImageDraw.Draw(tile)

    # White rounded-square tile with a hairline gray border for contrast on white UI.
    inset = max(1, round(n * 0.012))
    radius = round(n * 0.17)
    border = max(SS, round(n * 0.008))
    draw.rounded_rectangle(
        [inset, inset, n - 1 - inset, n - 1 - inset],
        radius=radius,
        fill=(255, 255, 255, 255),
        outline=(220, 220, 220, 255),
        width=border,
    )

    font_path = FONT_PATH if FONT_PATH.exists() else FONT_FALLBACK
    # Slightly larger + heavier for tiny tray icons so the serifs stay legible.
    max_w = n * (0.92 if size <= 24 else 0.78)
    max_h = n * (0.78 if size <= 24 else 0.66)
    stroke = SS // 2 if size <= 24 else 0
    font_size = int(n * 0.75)
    while font_size > 8:
        font = ImageFont.truetype(str(font_path), font_size)
        bb = draw.textbbox((0, 0), "W", font=font, stroke_width=stroke)
        if (bb[2] - bb[0]) <= max_w and (bb[3] - bb[1]) <= max_h:
            break
        font_size -= 2

    bb = draw.textbbox((0, 0), "W", font=font, stroke_width=stroke)
    x = (n - (bb[2] - bb[0])) / 2 - bb[0]
    y = (n - (bb[3] - bb[1])) / 2 - bb[1]
    draw.text((x, y), "W", font=font, fill=(0, 0, 0, 255),
              stroke_width=stroke, stroke_fill=(0, 0, 0, 255))

    return tile.resize((size, size), Image.Resampling.LANCZOS)


def main() -> None:
    ASSETS.mkdir(parents=True, exist_ok=True)
    ICO_OUT.parent.mkdir(parents=True, exist_ok=True)
    images = [render(s) for s in SIZES]
    images[-1].save(
        ICO_OUT,
        format="ICO",
        sizes=[(s, s) for s in SIZES],
        append_images=images[:-1],
        bitmap_format="bmp",  # classic DIB entries: works on every Windows version
    )
    images[-1].save(PNG_OUT, format="PNG")
    print(f"wrote {ICO_OUT} ({ICO_OUT.stat().st_size} bytes)")
    print(f"wrote {PNG_OUT} ({PNG_OUT.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
