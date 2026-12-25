#!/usr/bin/env python3
"""Install a runtime mapping from Android font names to Aurora system fonts."""
import argparse
import os
from pathlib import Path

SAIL = "/usr/share/fonts/sail-sans-pro/"
DEJAVU = "/usr/share/fonts/dejavu/"
LIBERATION = "/usr/share/fonts/liberation/"
FONT_LINKS = {
    "Roboto-Thin.ttf": SAIL + "SailSansPro-ExtraLight.ttf",
    "Roboto-ThinItalic.ttf": DEJAVU + "DejaVuSans-Oblique.ttf",
    "Roboto-Light.ttf": SAIL + "SailSansPro-Light.ttf",
    "Roboto-LightItalic.ttf": DEJAVU + "DejaVuSans-Oblique.ttf",
    "Roboto-Regular.ttf": SAIL + "SailSansPro-Light.ttf",
    "Roboto-Italic.ttf": DEJAVU + "DejaVuSans-Oblique.ttf",
    "Roboto-Medium.ttf": SAIL + "SailSansPro-Light.ttf",
    "Roboto-MediumItalic.ttf": DEJAVU + "DejaVuSans-Oblique.ttf",
    "Roboto-Bold.ttf": LIBERATION + "LiberationSans-Bold.ttf",
    "Roboto-BoldItalic.ttf": DEJAVU + "DejaVuSans-BoldOblique.ttf",
    "Roboto-Black.ttf": LIBERATION + "LiberationSans-Bold.ttf",
    "Roboto-BlackItalic.ttf": DEJAVU + "DejaVuSans-BoldOblique.ttf",
    "RobotoCondensed-Light.ttf": DEJAVU + "DejaVuSansCondensed.ttf",
    "RobotoCondensed-LightItalic.ttf": DEJAVU + "DejaVuSansCondensed-Oblique.ttf",
    "RobotoCondensed-Regular.ttf": DEJAVU + "DejaVuSansCondensed.ttf",
    "RobotoCondensed-Italic.ttf": DEJAVU + "DejaVuSansCondensed-Oblique.ttf",
    "RobotoCondensed-Medium.ttf": DEJAVU + "DejaVuSansCondensed.ttf",
    "RobotoCondensed-MediumItalic.ttf": DEJAVU + "DejaVuSansCondensed-Oblique.ttf",
    "RobotoCondensed-Bold.ttf": DEJAVU + "DejaVuSansCondensed-Bold.ttf",
    "RobotoCondensed-BoldItalic.ttf": DEJAVU + "DejaVuSansCondensed-BoldOblique.ttf",
    "NotoSerif-Regular.ttf": DEJAVU + "DejaVuSerif.ttf",
    "NotoSerif-Italic.ttf": DEJAVU + "DejaVuSerif-Italic.ttf",
    "NotoSerif-Bold.ttf": DEJAVU + "DejaVuSerif-Bold.ttf",
    "NotoSerif-BoldItalic.ttf": DEJAVU + "DejaVuSerif-BoldItalic.ttf",
    "DroidSansMono.ttf": DEJAVU + "DejaVuSansMono.ttf",
    "CutiveMono.ttf": DEJAVU + "DejaVuSansMono.ttf",
    "ComingSoon.ttf": SAIL + "SailSansPro-Light.ttf",
    "DancingScript-Regular.ttf": DEJAVU + "DejaVuSerif-Italic.ttf",
    "DancingScript-Bold.ttf": DEJAVU + "DejaVuSerif-BoldItalic.ttf",
    "CarroisGothicSC-Regular.ttf": SAIL + "SailSansPro-Light.ttf",
}


def install(source, destination):
    source, destination = Path(source), Path(destination)
    if not source.is_dir():
        raise ValueError("Android runtime font directory is missing: {}".format(source))
    destination.mkdir(parents=True, exist_ok=True)
    for name in FONT_LINKS:
        if not (source / name).is_file():
            raise ValueError("Missing Android font: {}".format(source / name))
    for path in source.iterdir():
        if path.name not in FONT_LINKS or not path.is_file():
            raise ValueError("Unmapped Android font entry: {}".format(path))
    for name in FONT_LINKS:
        output = destination / name
        if output.is_symlink() or output.is_file():
            output.unlink()
        elif output.exists():
            raise ValueError("Unexpected staged font entry: {}".format(output))
    marker = destination / ".acl-system-font-links"
    if marker.is_symlink():
        marker.unlink()
    marker.write_text("".join(name + "\t" + FONT_LINKS[name] + "\n" for name in sorted(FONT_LINKS)),
                      encoding="ascii")
    os.chmod(str(marker), 0o644)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source")
    parser.add_argument("destination")
    args = parser.parse_args()
    install(args.source, args.destination)
    print("Android fonts: installed {} system font mappings".format(len(FONT_LINKS)))


if __name__ == "__main__":
    main()
