"""The pictures of the game picker, made on the player's PC from the player's own disc: a moment
of the game's opening with its title below. A picture of the player's own, next to the disc and
with its name (.png), is used instead (src/main.c)."""
import shutil
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

# picture of the opening (video frame), what part of it (centre, 0..1), the game's colour, the title's frame
SCENES = {"ac1-us": (6120, 0.45, (230, 120, 40), 520), "acpp-us": (3070, 0.48, (40, 190, 120), 520),
          "moa-us": (6500, 0.45, (205, 40, 40), 520)}
SIZE = (720, 760)


def shots(exe, cue, work, frames, skip, hide):
    """Pictures of the video frames wanted, drawn by the game itself without a window."""
    work.mkdir(parents=True, exist_ok=True)
    out = {}
    last = max(frames)
    cmd = [str(exe), "--cue", str(cue), "--saves", str(work / "cards"), "--headless", "--turbo", "--mute",
           "--frames", str(last), "--shots", "10", "--dump", str(work / "s.bmp"), "--stall", "0"]
    if skip:
        cmd += ["--skip-intros", "1"]
    subprocess.run(cmd, cwd=str(work), stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=600, **hide)
    for f in frames:
        for near in (0, 10, -10, 20, -20):
            p = work / ("s-%05d.bmp" % ((f + near) // 10 * 10))
            if p.exists():
                out[f] = Image.open(p).convert("RGB")
                out[f].load()
                break
    for p in work.glob("s-*.bmp"):
        p.unlink()
    return out


def title_of(img):
    """The lettering at the top of the title screen, above the small print, with how solid it is (its background is black)."""
    w, h = img.size
    top = img.crop((0, 0, w, int(h * 0.562)))
    solid = top.convert("L").point(lambda v: min(255, max(0, v - 14) * 5))
    box = solid.point(lambda v: 255 if v > 60 else 0).getbbox()
    if not box:
        return None
    return top.crop(box), solid.crop(box)


def down(start, length, top):
    """A strip as high as the card: nothing down to start, then rising to top."""
    H = SIZE[1]
    strip = Image.new("L", (1, H))
    for y in range(H):
        strip.putpixel((0, y), int(max(0.0, min(1.0, (y / H - start) / length)) * top))
    return strip.resize(SIZE)


def card(scene, logo, centre, tint):
    W, H = SIZE
    w, h = scene.size
    scene = scene.crop((int(w * 0.01), int(h * 0.02), int(w * 0.99), int(h * 0.98)))
    ph = int(H * 0.86)
    pic = scene.resize((int(scene.width * ph / scene.height), ph), Image.LANCZOS)
    pic = pic.filter(ImageFilter.MedianFilter(3)).filter(ImageFilter.UnsharpMask(2.4, 80, 2))
    bright = sorted(pic.convert("L").resize((60, 60)).tobytes())[int(3600 * 0.97)]
    pic = ImageEnhance.Brightness(pic).enhance(min(1.7, max(1.0, 215 / max(bright, 1))))
    pic = ImageEnhance.Contrast(pic).enhance(1.08)
    x = max(0, min(pic.width - W, int(pic.width * centre - W / 2)))
    out = Image.new("RGB", SIZE, (6, 7, 10))
    out.paste(pic.crop((x, 0, x + W, ph)), (0, 0))
    out.paste(tuple(int(v * 0.20) for v in tint), (0, 0, W, H), down(0.42, 0.38, 255))      # the game's colour from below
    out.paste((4, 4, 6), (0, 0, W, H), down(0.80, 0.20, 150))
    if logo:
        rgb, solid = logo
        k = min(W * 0.90 / rgb.width, H * 0.36 / rgb.height)
        size = (int(rgb.width * k), int(rgb.height * k))
        rgb, solid = rgb.resize(size, Image.LANCZOS), solid.resize(size, Image.LANCZOS)
        at = ((W - size[0]) // 2, int(H * 0.955) - size[1])
        glow = Image.new("L", SIZE, 0)
        glow.paste(solid, at)
        out.paste((0, 0, 0), (0, 0, W, H), glow.filter(ImageFilter.GaussianBlur(14)).point(lambda v: int(v * 0.85)))
        out.paste(rgb, at, solid)
    ImageDraw.Draw(out).rectangle((0, H - 7, W, H), fill=tint)
    return out


def make(name, cue, exe, out, work, hide):
    frame, centre, tint, title_frame = SCENES.get(name, SCENES["ac1-us"])
    shutil.rmtree(work, ignore_errors=True)
    scene = shots(exe, cue, work, [frame], False, hide)[frame]
    logo = title_of(shots(exe, cue, work, [title_frame], True, hide)[title_frame])
    out.mkdir(parents=True, exist_ok=True)
    card(scene, logo, centre, tint).save(out / f"{name}.png")
