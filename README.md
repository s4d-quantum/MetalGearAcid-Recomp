# Metal Gear Acid Recomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Source-only Windows static recompilation of **Metal Gear Acid
(ULUS-10006 v1.00)**. The project uses the PSP static recompiler/runtime fork
developed for the Killzone: Liberation recompilation.

No game executable, generated game C, disc data, or other copyrighted game
assets belong in this repository. You must supply your own supported USA disc.


> [!NOTE]
> **Why isn't there just an .exe to download?** Two reasons. First, safety:
> please don't download random .exe files from the internet, even from
> GitHub releases, including this one if it ever shows up! It's just good
> practice to be careful about what you run on your computer. Second, it's
> the law: this project doesn't own Metal Gear Acid, so it's not
> allowed to hand out a ready-to-play build of the game. Instead, you build
> the program yourself from this source code and combine it with a copy of
> the game disc that you already legally own. That way nobody's copyrighted
> game data ever leaves your own computer.

## Development status

This project is under active development. Treat current builds as experimental.

## Repository

[Tzeentchnet/MetalGearAcid-Recomp](https://github.com/Tzeentchnet/MetalGearAcid-Recomp)

Clone with the tested public runtime fork:

```powershell
git clone --recurse-submodules `
  https://github.com/Tzeentchnet/MetalGearAcid-Recomp.git
```

The parent tracks the maintained `Tzeentchnet/psp-recomp` `main` branch and
pins commit `20c15cf` (current `main`, with the SMAA, performance-stats and
cross-platform runtime work, plus Windows build and test fixes).
The legacy `kzl` branch remains available for compatibility.

## Documentation

- [Documentation index](docs/README.md)
- [Project status](docs/STATUS.md)
- [Project completion plan](docs/PLAN.md)
- [Evidence-backed findings](docs/FINDINGS.md)
- [Upstream framework improvements](docs/UPSTREAM.md)
- [Reproduction and acceptance checks](docs/REPRODUCTION.md)

## Requirements

These are for Windows. On Linux, go to [Linux](#linux).

- Windows 10/11 x64
- Git with submodule support (not needed for a release zip)
- Python 3.11 or newer (setup can install it with winget)
- CMake 3.25 or newer and Ninja (included with the Build Tools' C++ CMake
  tools)
- Visual Studio 2022 Build Tools with clang-cl, MSVC libraries, and a Windows
  SDK (setup can install them)
- SDL3 when enabling the D3D12 or Vulkan renderer (setup can download it)
- Vulkan SDK for the combined build or the Vulkan renderer. A standard
  `C:\VulkanSDK\<version>` install is detected automatically.

## Quick setup

The guided installer verifies the disc image, downloads or initializes the
pinned runtime fork, extracts the required files, generates native sources,
detects the Visual Studio build environment, builds the selected renderer, and
remembers the disc location for the launcher.

Double-click `Install Metal Gear Acid.bat` and enter the disc path when
prompted. Setup offers to:

- install Python 3.13 with winget when no Python 3.11+ is found;
- install Visual Studio 2022 Build Tools with the C++ Clang tools when they
  are missing (several gigabytes; you accept Microsoft's license terms);
- build the recommended D3D12 renderer, downloading the pinned SDL3 3.4.20
  development package from GitHub and checking its SHA-256. Answer `n` for
  the software renderer, which needs no SDL3.

The same setup runs from a terminal:

```powershell
python install.py "C:\path\to\Metal Gear Acid (USA).iso" `
  --renderer d3d12 --download-sdl3
```

`--renderer combined` builds one executable with D3D12, Vulkan and software
renderers, chosen in `graphics.ini`; it needs the Vulkan SDK. `--software-only`
(or `--renderer software`) builds the dependency-light software/GDI renderer,
which needs neither SDL3 nor the Vulkan SDK. `--renderer vulkan` builds the
dedicated Vulkan renderer.

`--install-build-tools` installs missing Build Tools without asking, and
`--sdl3-dir "C:\path\to\SDL3\cmake"` uses an SDL3 package you already have;
without either SDL3 option, CMake downloads its pinned SDL3 package. The
installer reports missing Git, CMake, Ninja, Visual Studio, Clang, Vulkan SDK,
or Windows SDK components with an actionable error. It also works from a source
archive by cloning the exact runtime commit recorded in `config\mga.toml`.

The disc can be an `.iso`, a `.cso` (CISO v1/v2), or a `.chd` made with
`chdman createdvd`. Setup converts a CSO or CHD once to
`build\mga\disc\Metal Gear Acid (USA).iso`, checking every CHD hunk and the
image's SHA-1, and the game runs from that copy.

Running setup again is quick: `build\mga\install_stamp.json` records what was
extracted, generated and built, and steps whose inputs are unchanged are
skipped. Pass `--force` to redo everything.

When setup completes, double-click `Launch Metal Gear Acid.bat`. It takes
`--game "C:\path\to\disc.iso"` for shortcuts and scripts, and
`--data-dir "C:\path"` to keep settings and saves elsewhere; other arguments,
such as `--fullscreen`, go to the game.

### Settings, saves and logs

Settings (`graphics.ini`, `input.ini`), saves (`memstick\PSP\SAVEDATA`) and
logs (`logs\mga.log`) share one
data folder: `%LOCALAPPDATA%\Metal Gear Acid Recomp` by default, or the folder
in `SR_DATA_DIR` / `--data-dir`. The first launch copies settings and saves
from the locations older versions used (beside `mga.exe` and the repository's
`memstick\`); the originals stay where they were. `SR_SETTINGS_DIR`,
`SR_MEMSTICK` and `SR_LOG_FILE` still override single locations, and `SR_LOG=0`
turns the log off.

F11 switches between a window and full screen. `--fullscreen` starts full
screen, as does RecompLauncher's Big Picture mode
(`RECOMPLAUNCHER_MODE=bigpicture`).

The window that opens before the game has the turn speed-up and the four pacing factors. For the other settings,
edit `graphics.ini` with the game closed; your comments in it stay.

The renderers do not offer the same settings:

- **D3D12** (default): turn speed-up, action pacing, mouse, texture packs and saves.
- **Vulkan** (`renderer = vk`): also widescreen, UI scale, post-processing, the F1 settings and your own buttons in
  the game's prompts. Build it with `--renderer combined` or `--renderer vulkan`; this needs the Vulkan SDK.

If `graphics.ini` asks for something the renderer cannot do, `logs\mga.log` names it.

### Reporting a problem

The logs of the last five runs are kept: `mga.log`, `mga.previous.log`, `mga.previous-2.log` and so on. If the
game crashes, the end of its log says where.

**Collect Diagnostics** under **Problems?** in the F1 settings puts the logs, your settings and a description of your
computer in one zip file in the `diagnostics` folder beside the logs folder. It holds no saves or game data, and
your user name and home folder are taken out. `mga --diagnostics` does the same with the game closed.
Attach the file to your report.

### RecompLauncher

Each release zip carries a `recomplauncher.json`, so
[RecompLauncher](https://recomplauncher.com) can set the game up: pick your
USA `.iso`, `.cso` or `.chd`, and the launcher runs
`Install Metal Gear Acid.bat --prepare <disc>`. Two setup ticks map to
installer options: **Build the D3D12 renderer** (on by default;
`--renderer d3d12 --download-sdl3`) and **Install the build tools if they are
missing** (off until the player accepts Microsoft's license;
`--install-build-tools`). The launcher starts `Launch Metal Gear Acid.bat
--game <disc>` without its settings windows (`MGA_NONINTERACTIVE=1`) and with
`SR_DATA_DIR` set to the game's data folder, so settings, saves and logs live
there. The launcher's settings page exposes the internal resolution, full
screen, and the keyboard and controller bindings in `input.ini`; its Logs
action opens the log folder.

Releases are made by pushing a `v*` tag: `.github/workflows/release.yml` runs
`tools\package_release.py`, which zips the tracked sources and the pinned
runtime into `MetalGearAcid-Recomp-<tag>-Windows-x64.zip`.

### Manual setup

Initialize the runtime fork:

```powershell
git submodule update --init --recursive
```

Extract the verified disc and every plaintext bundled PRX:

```powershell
python tools\mga\extract.py "C:\path\to\Metal Gear Acid (USA).iso"
```

Generate the relocated image, import map, function inventory, and split C:

```powershell
python tools\mga\gen.py
```

From a Visual Studio x64 developer shell, build the combined executable:

```powershell
cmake --preset clang-cl
cmake --build --preset clang-cl --target mga_driver
```

This builds D3D12, Vulkan, and software rendering into
`out\build\clang-cl\mga.exe`. CMake downloads the pinned SDL3 package when
needed and copies SDL3, required VFPU tables, and fonts beside the executable.

The deterministic software-only baseline remains available separately:

```powershell
cmake --preset clang-cl-software
cmake --build --preset clang-cl-software --target mga_driver
```

The `clang-cl-d3d12` and `clang-cl-vulkan` presets remain available for
backend-isolated diagnostics.

D3D12 and Vulkan use PSP-quantized nearest/bilinear texture sampling and
integer texture-function/fog math by default. Set `SR_GPU_PSP_SAMPLER=0` only
for A/B diagnostics against host hardware filtering.

Run it against the same verified disc:

```powershell
$env:PSP_ISO = "C:\path\to\Metal Gear Acid (USA).iso"
$env:SR_FPS_COUNTER = "1"
out\build\clang-cl\mga.exe --boot `
  build\mga\gen\mga_image.bin 08804000 0880432c none --gui
```

For a local Windows checkout, double-click `Launch Metal Gear Acid.bat`. The
launcher prefers the combined build, opens the Metal Gear Acid graphics and
controller settings, and starts the executable with the persisted renderer
choice. It falls back to software-only or dedicated compatibility builds when
needed. Set `MGA_RENDERER=d3d12`, `MGA_RENDERER=vulkan`, or
`MGA_RENDERER=software` only when an environment override is useful for
automation.

When only separate D3D12, Vulkan, or software builds exist and there is more
than one, the launcher prompts for D3D12 (recommended), Vulkan, or the
software/GDI reference renderer; RecompLauncher (`MGA_NONINTERACTIVE=1`) picks
the best one without asking. The launcher first uses `--game`, then `PSP_ISO`
when set, then the disc path saved by the installer, and finally
`Metal Gear Acid (USA)\Metal Gear Acid (USA).iso`.

The first GUI run creates `graphics.ini` and `input.ini` in the data folder
(see [Settings, saves and logs](#settings-saves-and-logs)) and opens
controller setup. Run `mga.exe` directly without `SR_DATA_DIR` or
`--data-dir` and they stay beside the executable, with saves in the working
directory's `memstick\`, as before. Metal Gear Acid exposes standard PSP
button bindings without the Killzone-specific twin-stick controls. The runtime
uses its conservative one-million-instruction fallback cap; override it only
for diagnostics with `SR_INTERP_MAX_STEPS`.

### Mouse

The mouse works the game's own card menu; nothing in the rules changes.

| Action | Effect |
|---|---|
| Point at a card, a facing or a list row | Selects it |
| Left click on the selected card, or on USE / MOVE | Plays it |
| Left click on another card | Selects it |
| Left click on a highlighted cell | Walks the cursor there; a second click confirms |
| Left click on your own cell | Clears the path |
| Left click on an attack target | Selects it and turns the camera to it; a second click attacks |
| Left click on a throw target cell | Moves the target one cell towards the pointer; a click on the marked cell throws |
| Left click on cards while discarding | Picks them; once two are picked, any click confirms |
| Left click on a facing or a list row | Selects and confirms it |
| Left click during dialogue, or in a menu without mouse support | OK (circle) |
| Right click | Cancel (cross) |
| Wheel | Previous / next card or target; turns the camera while moving; up / down elsewhere |

Keys and pad buttons keep working and always win over the mouse. Set
`pointer.enabled = false` in `input.ini`, or pass `--mouse-control off`, to get
the plain `mouse.*` button bindings back.

### Controllers and keys

Most controllers work when you plug them in, also during the game. Whoever presses a button plays, so you can
change between controllers.

The F1 settings (Vulkan renderer) have these under **Input**; open them with F1 or by pressing the right stick:

| Setting | What it does |
|---|---|
| **Buttons** | Changes which button or key does what. Choose one, then **Replace** or **Add another**, and press the new one. If it was already in use, the two change places |
| **Swap Circle and Cross** | Puts OK on the lower button |
| **Reset Buttons** | Goes back to the original buttons |
| **Button Names** | Names buttons as on an Xbox, PlayStation or Nintendo controller. **Automatic** follows the one you use |
| **Show my buttons in the game's prompts** | The game's pictures show your button or key in place of the PSP's |

The same settings are in `input.ini` as `gamepad.*`, `keyboard.*`, `button_names` and `game_prompts`. Saving
from the F1 settings writes the file again without comments you added.

If a controller is not recognized or its buttons are mixed up, put a `gamecontrollerdb.txt` with a line for it in the
data folder. The [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) project has one.

### Turn speed-up

`turn_speed = N` in `graphics.ini` (1 to 8, default 1), `--turn-speed N`, or **Turn Speed-Up** in the F1
settings overlay runs the game at up to N times normal speed while it does not wait for you: in other
units' turns, between turns, and while your unit walks or attacks. Dialogue and scripted scenes keep
their speed. Sound is shortened to match without a change of pitch.

Press any button except triangle, or click, to go back to normal speed until your next turn or action.
The rules and the dice do not change with the speed. If the computer is too slow to draw every frame at
the chosen speed, frames are left out.

### Action pacing

Four settings shorten the parts of an action in which you only wait. Each is a factor from 1 (the
original, default) to 4. They work in battles only and combine with the turn speed-up.

| `graphics.ini` | Shortens |
|---|---|
| `pace_move` | Walking, for every unit |
| `pace_cutin` | The weapon close-up and the card names that stop the game |
| `pace_camera` | The camera's glide to whatever it follows; camera moves scripted by the game keep their speed |
| `pace_wait` | The cost counting up, the pauses between turns, and the wait after an attack |

They are also in the F1 settings overlay, or use `--pace 3` for all four and
`--pace move=2,wait=3` for some of them. Shooting and being hit keep their speed, because the dice are
rolled while they play.

### Graphics quality

The combined build offers **Automatic**, **D3D12 hardware**,
**Software reference**, and **Vulkan**. Automatic selects D3D12 when it is
compiled in.

For the highest-quality 4K path:

1. Select **D3D12 hardware**.
2. Select **8x (3840x2176)** internal resolution.
3. Select **2x xBRZ** or **3x xBRZ** texture upscaling.
4. Select **Full resolution (best quality)** D3D12 shading.
5. Press **F11** in the game window for borderless desktop fullscreen.

The PSP display is 480:272, so 8x is 3840x2176 rather than exactly 3840x2160.
Presentation preserves that aspect ratio and letterboxes instead of stretching
the image.

| Renderer | Internal GE resolution | Texture scaling | Role |
|---|---|---|---|
| D3D12 | 1x-8x | 1x-5x xBRZ | Recommended high-resolution renderer |
| Vulkan | 1x-8x | 1x-5x xBRZ | All settings; the only hardware renderer on Linux |
| Software | Native PSP resolution | None | Pixel-exact reference baseline |

xBRZ scales decoded game textures before hardware upload. It does not scale
framebuffer/render-target textures, and higher factors can use substantially
more GPU memory. D3D12 **Balanced** shading uses variable-rate shading on
supported GPUs; **Full resolution** shades every internal-resolution fragment.

The settings are kept in `graphics.ini` in the data folder. The equivalent
keys are `renderer`, `internal_resolution`, `texture_scale`, and
`d3d12_full_rate`.

### Using existing PSP saves

Close the game, then copy the complete Metal Gear Acid save folder from the
PSP Memory Stick's `PSP\SAVEDATA\` directory into the data folder's:

```text
memstick\PSP\SAVEDATA\
```

That is `%LOCALAPPDATA%\Metal Gear Acid Recomp\memstick\PSP\SAVEDATA\` by
default; RecompLauncher's **Saves** action opens it.

Keep the save folder and all files inside it together. Supported USA saves use
folder names beginning with `ULUS10006`; do not rename another region's save
to that prefix. For example, a folder named `ULUS10006002` must end up at
`memstick\PSP\SAVEDATA\ULUS10006002\`. It appears under **LOAD GAME**, not
necessarily **CONTINUE**.

To keep saves elsewhere, pass `--data-dir`, or set `SR_MEMSTICK` to an
alternate Memory Stick root that contains `PSP\SAVEDATA\` before starting the
launcher. Back up the original
save before copying or testing it. See
[Isolated memstick fixtures](docs/REPRODUCTION.md#7-isolated-memstick-fixtures)
for verified copy and validation commands.

### Save slots, backups and moving saves

The game asks which slot to use when you save or load. Pick one with the arrow keys or D-pad and the
game's confirm button, or click it; Escape goes back. Before a save is replaced you are asked.
Versions before P1.4-T3 did not ask and wrote every normal save to slot 001.

The last 10 versions of every slot, suspended battles (slot 000) included, are kept in `save-backups` in
the data folder. **Restore** under **Saves** in the F1 overlay puts the previous version back; the save it
replaces goes into the backups first. Set `SR_SAVE_BACKUPS` to another folder to keep them there, or to
`0` to keep none.

The same from the command line, with the game closed:

```bash
mga --saves list
mga --saves backups 001
mga --saves restore 001 [backup]
mga --saves export <folder> [slot ...] [--overwrite]
mga --saves import <folder> [slot ...] [--overwrite]
```

On Windows, write `"Launch Metal Gear Acid.bat"` in place of `mga`; on Linux, `run.sh`. On Windows, do not end a
folder in quotes with a backslash.

`<folder>` is a Memory Stick folder, that is, one with `PSP/SAVEDATA` in it. Give PPSSPP's to move saves
to PPSSPP or from it. A different save already in a slot stays unless you add `--overwrite`. When importing,
the save it replaces goes into the backups; when exporting, it is lost.

Normal saves made before P1.4-T3 load here but not in PPSSPP or on a PSP. Load them once and save again.

`SR_FPS_COUNTER=1` updates the window title every 500 ms with rolling FPS and
average frame time on GDI, Vulkan, and D3D12.

For repeatable profiling, `SR_PERF_FILE` writes per-presentation host/backend/
GPU timing and `SR_INTERP_PROFILE` writes aggregate fallback cost by module and
target. `SR_D3D12_CAPTURE_INTERNAL=1` preserves full scaled output for
resolution analysis. See [REPRODUCTION.md](docs/REPRODUCTION.md) for the
report tools and acceptance matrix.

Serialized D3D12 pipeline-library persistence is not a supported gameplay
setting: it removed the validation GPU on reuse. In-memory asynchronous PSOs
remain enabled; disk persistence requires the explicit
`SR_D3D12_UNSAFE_PSO_CACHE=1` diagnostic acknowledgement.

For deterministic tests, use the shared profiles in `config/` and create
isolated PPSSPP/native memstick roots with `tools\mga\memstick.py`; see
[REPRODUCTION.md](docs/REPRODUCTION.md). The front-end acceptance command
validates exact menu frames, input edges, the overlay route, fallback set, and
real-time XAudio2 output.

## Linux

You need your own disc image of the USA version (`.iso`, `.cso` or `.chd`), Python 3.11 or newer, about
5 GB of free disk space, and a graphics card with Vulkan. The first build takes a while.

### Install the tools

On Ubuntu, Debian and Mint:

```bash
sudo apt install -y git cmake ninja-build clang gcc g++ lld pkg-config \
  glslang-tools libvulkan-dev vulkan-tools \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev \
  libwayland-dev libdecor-0-dev libxkbcommon-dev libegl1-mesa-dev libgl1-mesa-dev \
  libpulse-dev libpipewire-0.3-dev libasound2-dev libudev-dev libdbus-1-dev
```

### Get the source code

```bash
git clone --recurse-submodules --branch linux-port \
  https://github.com/s4d-quantum/MetalGearAcid-Recomp.git
cd MetalGearAcid-Recomp
```

### Build and play

```bash
tools/package/linux_local_bundle.sh --iso "/path/to/your disc.iso" --install
```

This checks your disc, builds the game, and puts it in the folder `dist/mga-remaster`. `--install` also adds
**Metal Gear Acid** to your applications menu, with the icon from your disc. The first build downloads
SDL3 and Dear ImGui.

Start the game from the menu, or with `dist/mga-remaster/run.sh`. You can add options, such as
`--fullscreen` or `--turn-speed 4`. `run.sh --help` lists some.

**Keep the folder to yourself.** It holds program code made from the game, so you may not share it, upload
it or give it away. To let a friend play, send them to this page. They need their own disc.

### Good to know

- The game reads your disc image each time it starts. The folder only remembers where the image is.
  If you move the image, start the game once with `run.sh --game "/new/path.iso"`, or write the new path into
  `dist/mga-remaster/disc-path.txt`.
- `--copy-disc` puts a copy of the image (192 MB) in the folder. It stays there when you make the folder again.
- You can move the folder. Then add it to the menu again:
  `tools/package/linux_local_bundle.sh --no-build --output "/new/folder" --install`.
- After an update, run the same command again. It replaces the old folder in one step. It never replaces a folder
  it did not make, or one you put your own files in.
- To remove the game from the menu, use `tools/package/linux_local_bundle.sh --uninstall`. The game folder and
  your saves stay.
- `--appimage` also makes one AppImage file. You must have `appimagetool` already; the script does not
  download it. Do not share the AppImage either.
- `tools/package/linux_local_bundle.sh --help` lists every option.

### Where your files are

Settings, saves and logs are not in the game folder, so it is safe to make that folder again.

| What | Where |
|---|---|
| Settings | `~/.local/share/mga-remaster/graphics.ini` and `input.ini` |
| Saves | `~/.local/share/mga-remaster/ms0/PSP/SAVEDATA/` |
| Older versions of your saves | `~/.local/share/mga-remaster/save-backups/` |
| Logs of the last five runs | `~/.local/share/mga-remaster/logs/` |

`run.sh --data-dir <folder>` keeps all of them in another folder; the saves are then in
`memstick/PSP/SAVEDATA/` there. If you set `XDG_DATA_HOME`, it replaces `~/.local/share`.

If the game does not start, look at the end of `mga.log`. Started from the menu, the game shows a message when
something goes wrong. See also [Reporting a problem](#reporting-a-problem).

## License

The recompiler/runtime is derived in part from PPSSPP and is
GPL-2.0-or-later. See [LICENSE](LICENSE), [CREDITS.md](CREDITS.md), and the
runtime fork's license notices for full third-party provenance.
