<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Vitro Images

**Your pictures, at once and in full, in dark and light glass, for KDE Plasma 6.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="A photo of Rio de Janeiro at dusk in dark glass, with the other photos of the folder below it and the camera data beside it" width="860">
<img src="docs/light.webp" alt="A folder of photos as a grid, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro), [Vitro Shot](https://github.com/jvwaldrich0/vitro-shot) and [Vitro Monitor](https://github.com/jvwaldrich0/vitro-monitor). It works with any Plasma theme, and follows your colors and accent.

- **At once**: the next and the previous images are ready before you ask for them.
- **Zoom where you point**, fit, real size, pan, turn, mirror, full screen and slideshow.
- **The folder around it**, as a strip below the image or as a grid, sorted by name, date, size or kind.
- **Everything that Qt and KDE read**: JPEG, PNG, WebP, AVIF, HEIF, JPEG XL, camera RAW, TIFF, PSD, OpenEXR and more. SVG stays sharp at any zoom, and GIF, WebP and APNG move.
- **True colors and the right side up**: color profiles and the orientation of the camera are respected.
- **Crop, turn and mirror**, with undo. Save a copy, or replace the original after a question.
- **Details**: size, colors, date, camera, lens, exposure.
- **Copy, open with, drag to another app, trash with undo.**
- **Set as wallpaper**, on every screen, with undo.
- **Any width**: a narrow window has everything too.

## How light

Measured against Gwenview 26.12.0, one after the other in the same virtual screen, with photos of 24 megapixels:

| | Vitro Images | Gwenview |
|---|---|---|
| Start to the first image | 0.19 s | 0.42 s |
| Next image | 0.02 s | 0.37 s |
| Memory (PSS) with one image | 93 MB | 197 MB |
| Memory after 8 images | 87 MB | 728 MB |
| A JPEG of 300 megapixels | 0.6 s | 2.2 s |
| Processor, image open | 0% | 0% |

Asked for several images in a row without a pause, one of them took 0.06 s here. In the first second with the 300-megapixel image both use about 1.85 GB. Gwenview's window was the smaller of the two.

Vitro Images draws the image on the processor, so it is as smooth without a graphics card: 61 to 68 frames per second with software rendering while it zooms, pans and changes image.

## Good to know

- **Your originals are never changed without a question.** Turning or mirroring a JPEG only writes its orientation, so not one pixel is lost. The file is replaced in one step: if something fails, the old one is still there. Camera data is kept.
- **A bad file can't take the window with it.** Images are read by a helper process with limits of memory and time. If one crashes it, you see "This is not an image that can be shown", and go on.
- Images close to the open one are kept in at most 256 MB. The full pixels are loaded only when you zoom in.
- When memory is short, a huge image is shown smaller than it is, and the window says so.
- Thumbnails are the ones that Dolphin and Gwenview use too.
- The wallpaper is the file itself, so it has to stay where it is. A kind that Plasma may show with wrong colors or read slowly (RAW, OpenEXR, PSD, TIFF and others), or an image with changes that weren't saved, gets a copy in `~/.local/share/vitro-images/wallpapers`. The copies are never deleted for you. The lock screen isn't changed.
- Colors are converted to sRGB. The profile of your screen isn't used.

### Dynamic Island

[Dynamic Island](https://github.com/jvwaldrich0/dynamic-island) opens an image from the alert of its download, or of a screenshot that was just saved. That is in [a pull request](https://github.com/jvwaldrich0/dynamic-island/pull/51), not in a release yet.

## Not here

Drawing and writing on images, filters, light and color changes, resizing, red eyes, tags and ratings, albums, importing from a camera, printing, comparing side by side, and video. Gwenview, digiKam or Krita have these.

## Install

You need Qt 6.9 or later, KWindowSystem 6, KService 6, KIO 6, exiv2, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kwindowsystem kservice kio exiv2
sudo pacman -S --needed qt6-imageformats kimageformats libavif libheif libjxl libraw # more kinds of image
git clone https://github.com/jvwaldrich0/vitro-images
cd vitro-images
./install.sh
```

It installs for your user only, in `~/.local`. **Your default image viewer stays as it is**; to change it, use "Open with" in Dolphin or the Default Applications page of System Settings. Kinds that Gwenview doesn't announce, such as RAW and PSD, open from the window, by dragging, or with "Open with". `./install.sh --remove` takes it out.

## Keyboard

| Keys | |
|---|---|
| `Right`, `Page Down`, `N`, `Space` | Next image |
| `Left`, `Page Up`, `P`, `Backspace` | Previous image |
| `Home`, `End` | First, last |
| `+`, `-`, mouse wheel | Zoom |
| `1`, `F` | Real size, fit the window (middle click changes between them) |
| `Shift` + arrows | Move around a zoomed image |
| `F11`, double click | Full screen |
| `F5` | Slideshow |
| `R`, `L`, `H`, `V` | Turn right, turn left, mirror, flip |
| `C` | Crop: arrows move it, `Shift` + arrows resize it, `Ctrl` for bigger steps, `Enter` crops |
| `Ctrl+Z`, `Ctrl+Shift+Z` | Undo, redo |
| `Ctrl+Shift+S`, `Ctrl+S` | Save a copy, replace the original (it asks) |
| `Ctrl+C`, `Ctrl+Shift+C` | Copy the image, copy its path |
| `Ctrl+E` | Open with |
| `Delete` | Move to the trash |
| `I`, `T`, `G` | Details, strip, grid |
| `Space` in an animation | Pause |
| `Ctrl+O`, `Ctrl+Shift+O` | Open an image, open a folder |
| `Ctrl+,` | Preferences |
| `Ctrl+W`, `Ctrl+Q` | Close |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12.

- Tested on X11 and on Wayland (KWin), in virtual screens, with software rendering and with OpenGL on the processor.
- Broken files: 950 damaged images of 38 formats were read in four ways each, and none took the app down.
- **RAW was tried only with a DNG made for the test**, not with the files of real cameras.
- The wallpaper was tried with a real Plasma 6.7, on X11 and with two screens on Wayland, in virtual screens. Not tried: more than one activity, and undo back to a slideshow of wallpapers.
- Not tried: a real touchpad and pinch, a real mouse wheel on Wayland, a real graphics card, the window on more than one screen, screens in HDR, folders on the network.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. The tests make their own images: `cmake --build build --target tst_images && ctest --test-dir build`.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS), also for the photos in the images above.
