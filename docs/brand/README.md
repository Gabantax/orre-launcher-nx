# Orre Launcher artwork

![Orre Launcher at dusk](banner.png)

| Use | File |
| --- | --- |
| Full logo on a light or dark background | [Scalable SVG](orre-launcher.svg) or [transparent PNG](orre-launcher.png) |
| Social profile or Discord server | [Square avatar](avatar.png) with space for a circular crop |
| Social header | [3∶1 banner](banner.png) or [background only](orre-dusk.png) |
| Shared Discord Rich Presence badge | [Transparent emblem](../../build/icon.png) |
| Desktop | [Windows](../../build/icon.ico), [macOS](../../build/icon.icns) or [Linux](../../build/icon.png) |

## Updating the artwork

Edit the [emblem](../../build/icon.svg) and [lettering](../../build/wordmark.svg) as vectors. All letters are paths. The [watercolor landscape](orre-dusk.png) is the source for the banner.

Run `python3 build/make-art.py` from the project root with CairoSVG and Pillow installed. Check in the exported artwork with the sources. Both games use the same [Discord badge](../discord-art.md) from the main branch.
