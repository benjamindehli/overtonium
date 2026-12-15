#!/usr/bin/env python3
"""Writes the same author, copyright and place into every image in the repo.

Every image is first emptied of its metadata, keeping only what decides how
its colours show, then given:

- the creator, the credit and a copyright notice for the current year
- the licence, Creative Commons Attribution 4.0, and what it asks
- the place it comes from, as GPS and as city, region and country
- a title and a description, read from the alt text the pages give it, or
  from the table below for an image the pages leave without one

JPEG takes EXIF, IPTC and XMP. WebP takes EXIF and XMP, the XMP carrying the
IPTC fields. PNG takes EXIF, XMP and its own text chunks. An SVG takes an RDF
block in its metadata element.

Run it after rendering or encoding any image, since every encoder writes a
file without these. It needs exiftool.

    python3 Tools/tag_images.py              # every image git tracks
    python3 Tools/tag_images.py a.webp b.jpg # only these
"""

import datetime
import html
import re
import subprocess
import sys
from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"

IMAGE_SUFFIXES = {".jpg", ".jpeg", ".png", ".webp", ".svg"}

CREATOR = "Benjamin Dehli"
CREDIT = "Dehli Musikk"
WEBSITE = "https://www.dehlimusikk.no"
CITY = "Bø"
STATE = "Midt-Telemark"
COUNTRY = "Norway"
COUNTRY_CODE = "NOR"

# 59° 26' 44.69" N, 9° 5' 3.71" E, 193.1 m above sea level.
LATITUDE = 59 + 26 / 60 + 44.69 / 3600
LONGITUDE = 9 + 5 / 60 + 3.71 / 3600
ALTITUDE = 193.1

KEYWORDS = ["Overtonium", "Dehli Musikk", "additive synthesizer", "audio plugin"]

# Titles by file name. A file missing here takes its name, made readable.
TITLES = {
    "overtonium.png": "Overtonium",
    "overtonium.webp": "Overtonium",
    "overtonium-674.webp": "Overtonium",
    "overtonium-strips.png": "Overtonium channel strips",
    "overtonium-strips.webp": "Overtonium channel strips",
    "overtonium-bar.webp": "Overtonium top bar",
    "overtonium-playing-bar.webp": "Overtonium Playing bar",
    "overtonium-tuning-bar.webp": "Overtonium Tuning bar",
    "overtonium-wordmark.webp": "Overtonium wordmark",
    "overtonium-hero-mark.webp": "Overtonium wordmark",
    "overtonium-hero-mark-800.webp": "Overtonium wordmark",
    "overtonium-hero-back.webp": "Overtonium",
    "overtonium-hero-back-1180.webp": "Overtonium",
    "logo.png": "Overtonium wordmark",
    "icon.png": "Overtonium icon",
    "apple-touch-icon.png": "Overtonium icon",
    "dehli-musikk.svg": "Dehli Musikk",
}

# The names of the characters and machines a photo can show, by the word its
# file is named with: overtonium-photo-wheel.webp shows the organ Wheel was
# recorded from. An effect's machine is named with its effect first, and a
# machine with more than one photo has the part a photo shows after its name.
PHOTOS = {
    "wheel": "Wheel",
    "fm": "FM",
    "pd": "PD",
    "6581": "6581",
    "vco": "VCO",
    "combo": "Combo",
    "motor": "Motor",
    "coil": "Coil",
    "diode": "Diode",
    "valve": "Valve",
    "opamp": "Op-amp",
    "console-transformer": "Console, transformer",
    "console-compressor": "Console, compressor",
    "cassette": "Cassette",
    "preamp": "Preamp",
    "echo-tape": "Tape echo",
    "echo-bbd": "BBD echo",
    "reverb-spring": "Spring reverb",
}

# The licence of every image in the repo, which the README gives as well.
LICENCE = "https://creativecommons.org/licenses/by/4.0/"
USAGE_TERMS = (
    "Creative Commons Attribution 4.0. Credit Benjamin Dehli, link to the "
    "licence and say if you changed the image."
)

# Descriptions for images the pages show without alt text, or not at all.
DESCRIPTIONS = {
    "overtonium-hero-back.webp": "The Overtonium plugin window, the background of the front page.",
    "overtonium-hero-back-1180.webp": "The Overtonium plugin window, the background of the front page.",
    "overtonium-hero-mark.webp": "The Overtonium wordmark.",
    "overtonium-hero-mark-800.webp": "The Overtonium wordmark.",
    "logo.png": "The Overtonium wordmark, as the plugin window shows it.",
    "icon.png": "The Overtonium icon.",
    "apple-touch-icon.png": "The Overtonium icon.",
    "dehli-musikk.svg": "The Dehli Musikk logo.",
}


def tracked_images():
    names = subprocess.run(
        ["git", "ls-files"], cwd=ROOT, check=True, capture_output=True, text=True
    ).stdout.split()
    return [ROOT / n for n in names if Path(n).suffix.lower() in IMAGE_SUFFIXES]


def alt_texts():
    """Alt text by file name, from every img on the pages, srcset included,
    and from each page's og:image."""
    found = {}

    for page in DOCS.rglob("*.html"):
        text = page.read_text(encoding="utf-8")

        for tag in re.findall(r"<img\b[^>]*>", text, flags=re.S):
            alt = re.search(r'\balt="([^"]*)"', tag)
            if alt is None or not alt.group(1).strip():
                continue

            sources = re.findall(r'\bsrc="([^"]+)"', tag)
            srcset = re.search(r'\bsrcset="([^"]+)"', tag)
            if srcset:
                sources += [part.split()[0] for part in srcset.group(1).split(",")]

            for source in sources:
                found.setdefault(Path(source).name, html.unescape(alt.group(1)))

        image = re.search(r'property="og:image"\s+content="([^"]+)"', text)
        image_alt = re.search(r'property="og:image:alt"\s+content="([^"]+)"', text)
        if image and image_alt:
            found.setdefault(Path(image.group(1)).name, html.unescape(image_alt.group(1)))

    return found


def readable(name):
    stem = Path(name).stem
    card = re.fullmatch(r"overtonium-card(?:-(.+))?", stem)
    if card:
        return "Overtonium" + (f", {card.group(1).capitalize()}" if card.group(1) else "")
    photo = photo_name(name)
    if photo:
        return f"Overtonium, {PHOTOS[photo]}"
    if stem.startswith("overtonium-video"):
        return "Overtonium video"
    return stem.replace("-", " ").replace("_", " ").capitalize()


def photo_name(name):
    """The PHOTOS key an equipment photo is named with, or None."""
    photo = re.fullmatch(r"overtonium-photo-(.+?)(?:-\d+)?\.webp", name)
    if photo and photo.group(1) in PHOTOS:
        return photo.group(1)
    return None


def tag_raster(path, title, description, copyright_notice):
    suffix = path.suffix.lower()

    args = [
        "exiftool",
        "-q",
        "-overwrite_original",
        # Emptied first, keeping what decides how the colours show.
        "-all=",
        "--ICC_Profile:all",
        # EXIF
        f"-EXIF:Artist={CREATOR}",
        f"-EXIF:Copyright={copyright_notice}",
        f"-EXIF:ImageDescription={description}",
        f"-EXIF:XPTitle={title}",
        f"-EXIF:XPAuthor={CREATOR}",
        f"-EXIF:XPKeywords={';'.join(KEYWORDS)}",
        "-EXIF:GPSLatitudeRef=N",
        f"-EXIF:GPSLatitude={LATITUDE:.8f}",
        "-EXIF:GPSLongitudeRef=E",
        f"-EXIF:GPSLongitude={LONGITUDE:.8f}",
        "-EXIF:GPSAltitudeRef=Above Sea Level",
        f"-EXIF:GPSAltitude={ALTITUDE}",
        # XMP, which carries the IPTC fields in the formats without IPTC.
        f"-XMP-dc:Creator={CREATOR}",
        f"-XMP-dc:Rights={copyright_notice}",
        f"-XMP-dc:Title={title}",
        f"-XMP-dc:Description={description}",
        f"-XMP-photoshop:Credit={CREDIT}",
        f"-XMP-photoshop:City={CITY}",
        f"-XMP-photoshop:State={STATE}",
        f"-XMP-photoshop:Country={COUNTRY}",
        f"-XMP-photoshop:Headline={title}",
        f"-XMP-iptcCore:CountryCode={COUNTRY_CODE}",
        f"-XMP-iptcCore:CreatorWorkURL={WEBSITE}",
        "-XMP-xmpRights:Marked=True",
        f"-XMP-xmpRights:WebStatement={LICENCE}",
        f"-XMP-xmpRights:UsageTerms={USAGE_TERMS}",
        f"-XMP-cc:License={LICENCE}",
        f"-XMP-cc:AttributionName={CREATOR}",
        f"-XMP-cc:AttributionURL={WEBSITE}",
        f"-XMP-exif:GPSLatitude={LATITUDE:.8f}",
        f"-XMP-exif:GPSLongitude={LONGITUDE:.8f}",
        f"-XMP-exif:GPSAltitude={ALTITUDE}",
        "-XMP-exif:GPSAltitudeRef=Above Sea Level",
    ]
    args += [f"-XMP-dc:Subject={k}" for k in KEYWORDS]

    if suffix in (".jpg", ".jpeg"):
        args += [
            "-IPTC:CodedCharacterSet=UTF8",
            f"-IPTC:By-line={CREATOR}",
            f"-IPTC:Credit={CREDIT}",
            f"-IPTC:CopyrightNotice={copyright_notice}",
            f"-IPTC:ObjectName={title}",
            f"-IPTC:Headline={title}",
            f"-IPTC:Caption-Abstract={description}",
            f"-IPTC:City={CITY}",
            f"-IPTC:Province-State={STATE}",
            f"-IPTC:Country-PrimaryLocationCode={COUNTRY_CODE}",
            f"-IPTC:Country-PrimaryLocationName={COUNTRY}",
        ]
        args += [f"-IPTC:Keywords={k}" for k in KEYWORDS]

    if suffix == ".png":
        args += [
            f"-PNG:Title={title}",
            f"-PNG:Author={CREATOR}",
            f"-PNG:Description={description}",
            f"-PNG:Copyright={copyright_notice}",
        ]

    # A PNG's colour chunks go with the rest, so they are copied back.
    if suffix == ".png":
        kept = subprocess.run(
            ["exiftool", "-s3", "-SRGBRendering", "-Gamma", str(path)],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
        if kept:
            args += ["-tagsFromFile", "@", "-SRGBRendering", "-Gamma"]

    subprocess.run(args + [str(path)], check=True)


def tag_svg(path, title, description, copyright_notice):
    text = path.read_text(encoding="utf-8")
    text = re.sub(r"\s*<metadata\b.*?</metadata>", "", text, flags=re.S)

    block = (
        "<metadata>"
        '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"'
        ' xmlns:dc="http://purl.org/dc/elements/1.1/"'
        ' xmlns:cc="http://creativecommons.org/ns#">'
        '<rdf:Description rdf:about="">'
        f"<dc:title>{escape(title)}</dc:title>"
        f"<dc:description>{escape(description)}</dc:description>"
        f"<dc:creator>{escape(CREATOR)}</dc:creator>"
        f"<dc:publisher>{escape(CREDIT)}</dc:publisher>"
        f"<dc:rights>{escape(copyright_notice)}</dc:rights>"
        f"<dc:coverage>{escape(f'{CITY}, {STATE}, {COUNTRY}')}</dc:coverage>"
        f'<cc:license rdf:resource="{escape(LICENCE)}"/>'
        f"<cc:attributionName>{escape(CREATOR)}</cc:attributionName>"
        "</rdf:Description>"
        "</rdf:RDF>"
        "</metadata>"
    )

    opening = re.search(r"<svg\b[^>]*>", text)
    if opening is None:
        raise SystemExit(f"{path}: no svg element")

    text = text[: opening.end()] + block + text[opening.end() :]
    path.write_text(text, encoding="utf-8")


def main():
    paths = [Path(p).resolve() for p in sys.argv[1:]] or tracked_images()
    copyright_notice = f"© {datetime.date.today().year} {CREATOR} www.dehlimusikk.no"
    alts = alt_texts()

    for path in paths:
        name = path.name
        title = TITLES.get(name, readable(name))
        description = DESCRIPTIONS.get(name) or alts.get(name) or title + "."

        if path.suffix.lower() == ".svg":
            tag_svg(path, title, description, copyright_notice)
        else:
            tag_raster(path, title, description, copyright_notice)

        print(f"tagged {path.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
