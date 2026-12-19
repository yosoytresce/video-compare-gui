# <img src="https://github.com/user-attachments/assets/da615466-683e-4cc5-8380-32a98d743ba0" alt="Logo" width="32"/>&nbsp; video-compare

[![GitHub release](https://img.shields.io/github/release/pixop/video-compare?v=2)](https://github.com/pixop/video-compare/releases)

## Qué cambia en esta versión

*This fork adds a start-up window and other GUI features to [pixop/video-compare](https://github.com/pixop/video-compare). The original documentation, in English, continues [below](#about-video-compare).*

El programa original se usa desde la consola. Esta versión está pensada para usarse con el ratón en Windows: abres el programa, sueltas dos videos y ves en qué se diferencian y cuál conviene conservar.

![Comparación de dos versiones del mismo video, con las diferencias marcadas en rojo en la barra](docs/images/gui_diferencias.jpg)

| | video-compare original | Esta versión |
|---|---|---|
| **Elegir los videos** | Escribiendo las rutas en la consola | Con un clic, arrastrándolos o copiando sus dos rutas |
| **Al cerrar la comparación** | Termina el programa | Vuelve a la ventana de inicio, lista para otro par |
| **Ventana** | Por defecto, del tamaño del video | Maximizada, sin deformar el video y en el último monitor que usaste |
| **Videos desfasados** | Indicas el desfase a mano | Se alinean solos con el audio, o con la imagen si no hay audio |
| **Encontrar diferencias** | Las buscas tú | Marcadas en rojo en la barra; con **N** saltas a la siguiente |
| **Saber cuál es mejor** | Lo decides tú | Datos de cada video a su lado y la etiqueta **MEJOR** con el motivo |
| **Quedarte con el mejor** | Mueves los archivos a mano | Botón **Reemplazar** |

Las opciones de consola del original siguen disponibles.

### Ventana de inicio

![Ventana de inicio con un espacio para cada video](docs/images/gui_inicio.png)

Si arrastras dos videos, o copias sus dos rutas con la ventana abierta, la comparación empieza sola.

### Diferencias, aunque cambie la calidad

Las marcas rojas señalan los momentos en que cambia el contenido, no la resolución, el peso ni el bitrate. En la primera captura, el video de la derecha es más pequeño, le faltan los primeros 1.5 segundos y tiene dos cambios: un letrero y, más adelante, otro color. El programa los alineó y marcó los dos cambios.

Se aplica un solo desfase a todo el video. Si a uno le quitaron una escena de en medio, se marca todo lo que sigue.

### Cuál es mejor, y reemplazar

![Dos videos con la misma resolución; el de más peso aparece como MEJOR](docs/images/gui_mejor.jpg)

Gana el de más resolución y, si es la misma, el que pesa más. Con **Reemplazar** se queda el video de ese lado: toma la carpeta y el nombre del otro, que se va a la papelera de reciclaje. Siempre pide confirmación antes.

### Cómo obtenerla

Por ahora hay que [compilarla](#build). Las descargas, los paquetes y las instrucciones de instalación de más abajo son del programa original y no incluyen estos cambios. **Reemplazar** y el selector de archivos solo funcionan en Windows.

Más detalles, en inglés: [ventana de inicio](#built-in-start-up-window) y [búsqueda de diferencias](#finding-differences).

<sub>Las capturas usan el tráiler de [Sintel](https://durian.blender.org/), © Blender Foundation, con licencia [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Las copias de la derecha se recomprimieron para el ejemplo, y la primera se modificó a propósito.</sub>

## About video-compare

Split-screen video comparison tool written in C++14, utilizing FFmpeg libraries and SDL2. It provides
interactive navigation and playback controls, along with various analysis tools and customizable display options.

`video-compare` can be used to visually compare the impact of codecs, resizing algorithms, and other modifications
on two video files played in sync. The tool is versatile, allowing videos of differing resolutions, frame rates,
scanning methods, color formats, dynamic ranges, input protocols, container formats, codecs, or durations.

Thanks to FFmpeg's flexibility, `video-compare` is also capable of comparing images or image sequences.

## Installation

### Arch Linux

Install [via AUR](https://aur.archlinux.org/packages/video-compare):

```sh
git clone https://aur.archlinux.org/video-compare.git
cd video-compare
makepkg -sic
```

### Homebrew

Install [via Homebrew](https://formulae.brew.sh/formula/video-compare):

```sh
brew install video-compare
```

For more advanced use cases, it is also recommended to install [ffmpeg-full](https://formulae.brew.sh/formula/ffmpeg-full)
instead of the default FFmpeg:

```sh
brew install ffmpeg-full
```

The standard formula is somewhat minimal, while `ffmpeg-full` adds broader codec and format support (e.g., JPEG XL).

### Pre-compiled Windows 10 binaries

Pre-built Windows 10 x86 64-bit releases are available from [this page](https://github.com/pixop/video-compare/releases).
Download and extract the .zip-archive on your system, then run `video-compare.exe` from a command prompt.

### Compile from source

[Build it yourself](#build).

## GUI Launchers

### Built-in start-up window

Starting `video-compare` without two input files (for example by double-clicking `video-compare.exe`) opens a small start-up window with a left and a right slot. Click a slot to choose a file with the system file dialog (Windows), or drag a video onto it; dropping two files at once fills both slots. When a drop leaves both slots filled (two files at once, or one after the other), the comparison starts right away. Copying the paths of two videos while the window is open (for example with **Copy as path** in Windows Explorer) starts the comparison too; use **Ctrl+V** for paths copied before. Press **Comparar** (or Enter) to start the comparison. Any other command-line options given are kept. Closing the comparison window returns to an empty start-up window, so another pair can be picked; close the start-up window to quit. Both windows open on the monitor where the last one was closed, also the next time the program starts. On Windows, `video-compare.exe` is a GUI app: no console window opens, output still goes to the terminal it is started from, and when there is no terminal errors are shown in a message box.

Comparisons started from this window open maximized, with the video fitted to the screen at its own aspect ratio, and look for content differences as described below.

They also show the properties of each video on its own side: resolution, frame rate, bit rate, codec, color depth, duration and size. The better values are shown in green, and the better video is marked with **MEJOR** and the reason: the higher resolution wins; at the same resolution the larger file wins; if the size is the same too, HDR, color depth, frame rate and bit rate decide, in that order. **K** hides and shows these panels.

The **Reemplazar** button of a panel keeps that side's video and replaces the other one with it (Windows, local files). After a confirmation the comparison closes, the other video goes to the recycle bin, and the one kept is moved to its folder and takes its name. The file extension does not change, so replacing `movie.mp4` with an `.mkv` gives `movie.mkv`. Nothing is replaced if a step before that fails or another file already has that name.

### Finding differences

With `--find-differences` (always on for the start-up window) the two videos are analyzed in the background while they play:

- If one video starts earlier or later than the other, the offset is found from the audio, or from the picture when there is no usable audio, and corrected. If there is no clear match nothing is shifted. An explicit `--time-shift` is used as given.
- The moments where the content differs are marked in red in the progress bar. Resolution, bit rate, codec and frame rate differences are not marked. Hover a mark to see its time range.
- **N** jumps to the next difference, **Shift+N** to the previous one, and **G** cycles the sensitivity.

A single offset is applied to the whole video, so when a scene has been cut out or inserted in the middle, everything after it is marked. The analysis needs a single right video longer than a second and is not available with a time-shift multiplier.

### Windows

[Video-Compare GUI](https://github.com/TetzkatLipHoka/VideoCompareGUI) provides a graphical frontend with `video-compare` bundled, so no separate installation is required. Other community options include integration with **Beyond Compare** or **Total Commander**; see the [discussion](https://github.com/pixop/video-compare/issues/81).

### macOS

[Video-Compare GUI (macOS)](https://github.com/suomi35/VideoCompareGUI) is a native macOS frontend with drag-and-drop file selection, graphical configuration, and live command previews. It requires `video-compare` to be pre-installed.

## Screenshots

Visual compare mode:
![Visual compare mode](docs/images/screenshot_1.jpg?raw=true)

Subtraction mode (plus time-shift, 200% zoom, and magnification):
![Subtraction mode"](docs/images/screenshot_2.jpg?raw=true)

Vertically stacked mode:
![Stacked mode"](docs/images/screenshot_3.jpg?raw=true)

## Usage

By default, video-compare follows the operating system's display scaling. This is useful for
viewing HD 1080p videos on high-DPI displays:

    video-compare video1.mp4 video2.mp4

Enable high-DPI mode to display video pixels "1-to-1" where possible. Useful for e.g.
displaying UHD 4K video on a Retina 5K display:

    video-compare -d video1.mp4 video2.mp4

Increase bit depth to 10 bits per color component (8 bits is the default). Fidelity is increased while
performance takes a hit. Significantly reduces visible banding on systems with a higher grade display
and driver support for 30-bit color:

    video-compare -b video1.mp4 video2.mp4

Use a specific window size instead of deriving the window size from the video dimensions. The video
frame will be scaled to fit. If either width or height is left out, the missing value will be calculated
from the other specified dimension so that aspect ratio is maintained. Useful for downscaling high resolution
video onto a low resolution display:

    video-compare -w 1280x720 video1.mp4 video2.mp4

Size the window to fit the usable display bounds while maintaining the video’s aspect ratio. This option adjusts
for elements like taskbars or OS menus. Ideal for maximizing the viewing area while keeping the video dimensions
proportional to the screen:

    video-compare -W video1.mp4 video2.mp4

Automatic in-buffer loop playback, triggered when the buffer fills or end-of-file is reached, streamlines
video analysis by eliminating the need for manual replay initiation (bidirectional "ping-pong" mode, `pp`, is
also available):

    video-compare -a on video1.mp4 video2.mp4

Shift the presentation time stamps of the right video instead of assuming the videos are aligned. A
positive amount has the effect of delaying the left video while negative values conversely delays the
right video. Useful when videos are slightly out of sync:

    video-compare -t 0.080 video1.mp4 video2.mp4

Display videos stacked vertically at full size without a slider (`hstack` for horizontal stacking is
also supported):

    video-compare -m vstack video1.mp4 video2.mp4

Perform simpler comparison of a video with itself using double underscore (`__`) as a placeholder. This
enables tasks such as comparing the video with a time-shifted version of itself or testing various sets
of filters, without the need to enter the same, potentially long path twice:

    video-compare some/very/long/and/complicated/video/path.mp4 __

Preprocess one or both inputs via a list of FFmpeg video filters specified on the command line
(see [FFmpeg's video filters documentation](https://ffmpeg.org/ffmpeg-filters.html#Video-Filters)).
The Swiss Army knife for cropping/padding (comparing videos with different aspect ratios),
adjusting colors, deinterlacing, denoising, speeding up/slowing down, etc.:

    video-compare -l crop=iw:ih-240 -r format=gray,pad=iw+320:ih:160:0 video1.mp4 video2.mp4

Select a demuxer that cannot be auto-detected (such as VapourSynth):

    video-compare --left-demuxer vapoursynth script.vpy video.mp4

Explicit decoder selection for the right video:

    video-compare --right-decoder h264_cuvid video1.mp4 video2.mp4

Compare an AV1 video against itself with and without film grain synthesis applied (requires `libdav1d`; `export_side_data=film_grain` disables grain synthesis during decoding):

    video-compare --right-decoder libdav1d:export_side_data=film_grain input_av1.mkv __

Set the same hardware acceleration type for both videos:

    video-compare --hwaccel cuda video1.mp4 video2.mp4

Set the hardware acceleration type for the left video only:

    video-compare --left-hwaccel videotoolbox video1.mp4 video2.mp4

By default, HDR videos are automatically color space converted to sRGB with an initial 500-nit peak light
level. This default can be overridden with a custom peak light level, such as 850 nits. The specified peak
light level is then dynamically adjusted during decoding based on any MaxCLL metadata:

    video-compare -R 850 sdr_video.mp4 hdr_video.mp4

Map a 500-nit peak light level HDR video for an sRGB SDR display, and adjust the tone of the SDR video
to simulate the relative light level difference between the two videos on an actual HDR display:

    video-compare -T rel -L 500 hdr_video.mp4 sdr_video.mp4

Apply common filters to both videos and extend them with additional side-specific filters using the
placeholder resolution functionality. This structure also works for demuxer, decoder, and hardware
acceleration settings:

    video-compare -i yadif,hqdn3d -l setfield=bff,__ -r __,scale=iw/2:ih/2 video1.mp4 video2.mp4

Compare a reference (left) video against multiple renditions (right) by specifying more than two input paths.
Useful for comparing a reference encode to multiple renditions (e.g. different bitrates or encoder settings),
or for comparing ground truth, input, and model output in one session. Command-line settings are shared for all
right videos, and the active right video can be switched within the UI:

    video-compare reference.mp4 rendition1.mp4 rendition2.mp4

Override any command-line option for individual right videos using the `::` separator. Global settings
apply to all right videos by default, but can be overridden per-video:

    video-compare -r yadif input.mp4 output1.mp4 \
        output2.mp4::filters=__,scale=1920:-1 \
        output3.mp4::filters=::hwaccel=videotoolbox

The above features can be combined in any order, of course. Launch `video-compare` without any arguments to
see all supported options.

## Configuration file

To keep your preferred settings across launches, create a `video-compare.opt` file in the directory
from which you run `video-compare`. The file is loaded automatically and can contain the same
options you would normally pass on the command line. For example, to reverse the mouse wheel
zoom direction, add:

```text
--wheel-sensitivity -1
```

You can specify multiple options in the file. For a configuration stored elsewhere, use
`--options-file path/to/settings.opt`.

## Controls

### Basic

- `H`: Toggle on-screen help text for controls
- `V`: Toggle video info overlay
- `K`: Toggle info panels with the button to replace the other video
- `Space`: Toggle play/pause
- `,`: Toggle bidirectional in-buffer loop/pause
- `.`: Toggle forward-only in-buffer loop/pause
- `Escape`: Quit
- `Left arrow`: Seek 1 second backward
- `Right arrow`: Seek 1 second forward
- `Up arrow`: Seek 15 seconds forward
- `Down arrow`: Seek 15 seconds backward
- `Page up`: Seek 600 seconds forward
- `Page down`: Seek 600 seconds backward
- `Z`: Magnify area around cursor (shown in lower-left corner)
- `C`: Magnify area around cursor (shown in lower-right corner)
- `J`: Reduce playback speed
- `L`: Increase playback speed
- `A`: Move to the previous frame in the buffer
- `D`: Move to the next frame in the buffer
- `E`: Re-center view around mouse position
- `R`: Global re-center and reset zoom to 100% (x1)
- `S`: Swap left and right video
- `Tab`: Cycle through right videos
- `1`: Toggle hide/show left video
- `2`: Toggle hide/show right video
- `3`: Toggle hide/show HUD
- `4..9`: Viewport zoom 25–800%
- `0`: Toggle video/subtraction mode
- `+`: Time-shift right video 1 frame forward
- `-`: Time-shift right video 1 frame backward

### Advanced

- `P`: Print mouse position and pixel value under cursor to console
- `M`: Print image similarity metrics to console
- `F`: Save both frames and the on-screen content as PNG images
- `I`: Toggle fast/high-quality resizing for input alignment
- `T`: Toggle nearest-neighbor/bilinear video texture filtering
- `Y`: Cycle through subtraction modes
- `U`: Toggle luminance-only subtraction mode
- `W`: Fit and center window to current video view
- `X`: Show the current video frame and UI update rates (FPS)
- `F1`: Toggle Histogram window
- `F2`: Toggle Vectorscope window
- `F3`: Toggle Waveform window
- `Alt+Enter`: Toggle fullscreen
- `Shift+L`: Crop left video interactively
- `Ctrl+L`: Clear crop on left video
- `Ctrl+Shift+L`: Copy left crop to all right videos
- `Shift+R`: Crop right video interactively
- `Ctrl+R`: Clear crop on right video
- `Ctrl+Shift+R`: Copy right crop to left
- `Shift+B`: Crop both videos to the same area
- `Backspace`: Undo last crop operation
- `Shift+D`: Decode and advance one frame
- `Shift+A`: Seek to the previous frame (best with intra-frame formats)
- `Ctrl+Shift+D`: Seek to the next keyframe
- `Ctrl+Shift+A`: Seek to the previous keyframe
- `Shift+M`: Cycle display mode
- `Shift+S`: Cycle aspect view mode
- `Shift+F`: Select a region and save cutouts as PNGs
- `Shift+4..9`: Physical pixel scale 25–800%
- `Shift+X`: Print display state to console
- `Shift+W`: Restore saved window size
- `Ctrl+W`: Restore startup window size
- `Ctrl+Shift+W`: Save current window size
- `Ctrl+Shift+1..0`: Switch directly to right video 1–10
- `Ctrl+C` / `Cmd+C`: Copy the current timestamp of the left video to the clipboard
- `Ctrl+V` / `Cmd+V`: Paste a timestamp from the clipboard and seek to that position
- `Ctrl` + `+/-`: Time-shift right video by 10 frames
- `Alt` + `+/-`: Time-shift right video by 100 frames

### Mouse Controls

Move the mouse horizontally to adjust the movable slider position.

Use the mouse wheel to zoom in/out on the pixel under the cursor. Pan the view by moving the mouse while holding down the right button.

Left-click the mouse to perform a time seek based on the horizontal position of the mouse cursor relative to the window width (the target position is shown in the lower right corner).

### Other

Hold `Ctrl` or `Shift` for smaller relative seek, playback-speed, and zoom adjustments where available.
Availability may depend on conflicts with application shortcuts or operating system bindings.

## Build

### Requirements

Requires FFmpeg headers and development libraries to be installed, along with SDL2 and
its TrueType font rendering add on (libsdl2_ttf). SDL2 version 2.0.10 or later is now
specifically required for subpixel accuracy rendering capabilities. Users may need to
upgrade their existing SDL2 installation before compiling.

On Debian GNU/Linux the required development packages can be installed via `apt`:

```sh
apt install build-essential libavformat-dev libavcodec-dev libavfilter-dev libavutil-dev libswscale-dev libswresample-dev libsdl2-dev libsdl2-ttf-dev
```

On Fedora Linux the required development packages can be installed via `dnf`:

```sh
dnf install make gcc-c++ ffmpeg-devel SDL2-devel SDL2_ttf-devel
```

### Instructions

Compile the source code via GNU Make:

```sh
make
```

The linked `video-compare` executable will be created in the repository root. To perform a system wide installation:

```sh
make install
```

Note that root privileges are required to perform this operation in most environments (hint: use e.g. `sudo`).

## Notes

1. Audio playback is not supported.
2. Keep time-shifts below a few seconds for the best experience.
3. Seeks require re-synchronization on the closest keyframe (i.e., I-frame).

## Practical tips

### Send To Integration in Windows File Explorer

You can launch `video-compare` directly from Windows File Explorer when you only need to specify input files. Simply use:

**Right click → Send to → video-compare**

#### How it works

https://user-images.githubusercontent.com/8549626/166630445-c8c511b7-005f-48aa-83bc-0eb9676cfa2a.mp4

For quick access, select two files, right-click either one, then press:

- **N** to focus _Send to_
- **V** to select _video-compare_

#### Setup

To make _video-compare_ appear in the **Send to** menu:

1. Open the Run dialog (**Windows + R**)
2. Type `shell:sendto` and press Enter
3. Create a shortcut to `video-compare.exe` in this folder

Thanks to [couleurm](https://github.com/couleurm) for sharing this tip and providing the screen recording.

## Contributing

We're always looking for ways to improve and expand the tool. Your feedback and contributions are appreciated.

## Credits

`video-compare` was created by Jon Frydensbjerg (email: jon@pixop.com). The code is mainly based on
the excellent video player GitHub project: https://github.com/pockethook/player

Many thanks to the [FFmpeg](https://github.com/FFmpeg/FFmpeg), [SDL2](https://github.com/libsdl-org/SDL) and
[stb](https://github.com/nothings/stb) authors.

## License

`video-compare` is licensed under the [GNU General Public License version 2](LICENSE.md).
Third-party software and the corresponding license texts are listed in
[licenses/THIRD-PARTY-NOTICES.txt](licenses/THIRD-PARTY-NOTICES.txt).

Binary redistributions of `video-compare`, including installers, application bundles, and GUI
frontends that package the executable, must include `LICENSE.md` and the applicable third-party
notices and license texts. The simplest approach is to preserve the complete `licenses/` directory
unchanged.

Source code for each official release is available from the corresponding GitHub release and
repository tag. Redistributors of binary builds must also provide access to the complete
corresponding source code as required by GPLv2.
