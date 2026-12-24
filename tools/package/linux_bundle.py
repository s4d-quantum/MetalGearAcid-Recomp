#!/usr/bin/env python3
"""Build Metal Gear Acid from your own disc and make a folder that runs by itself.

The folder holds the game program, the SDL3 library, the data files the program
needs, their licences, a start script and a menu entry. It holds code made from
the game, so it is for you only: do not share it.
"""

import argparse
import ctypes
import errno
import json
import os
from pathlib import Path
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
import tomllib
import zlib

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = Path(__file__).resolve().parent
sys.path[:0] = [str(ROOT / "tools" / "mga"), str(ROOT)]
import discimage  # noqa: E402
import install  # noqa: E402
from iso9660 import Iso  # noqa: E402

APP = "mga-remaster"
MARKER = ".mga-remaster-bundle"
DESKTOP = f"{APP}.desktop"
ICON = f"{APP}.png"
ICON_SIZE = 256
# Marks a menu entry and an icon as ours, so that nothing else is replaced or removed.
ENTRY_KEY = "X-MGA-Remaster-Bundle="
ICON_COMMENT = b"Comment\0made by mga-remaster linux_local_bundle.sh"
DISC_COPY = Path("disc/ULUS-10006.iso")
DISC_PATH = "disc-path.txt"
SDL3 = "libSDL3.so.0"
BUILD_FILES = ("mga", "mga_image.bin")
BUILD_FOLDERS = ("assets", "font", "config", "shaders")
RUNTIME = "external/psp-recomp"
LICENSES = {
    "LICENSE": "LICENSE",
    "CREDITS.md": "CREDITS.md",
    f"{RUNTIME}/CREDITS.md": "psp-recomp-CREDITS.md",
    f"{RUNTIME}/third_party/at3_standalone/COPYING.LGPLv2.1": "at3_standalone-COPYING.LGPLv2.1",
    f"{RUNTIME}/third_party/ppsspp_savedata/COPYING.GPLv3": "ppsspp_savedata-COPYING.GPLv3",
    f"{RUNTIME}/third_party/ppsspp_savedata/README.md": "ppsspp_savedata-README.md",
    f"{RUNTIME}/third_party/smaa/LICENSE.txt": "SMAA.txt",
    f"{RUNTIME}/third_party/stb/LICENSE": "stb.txt",
    f"{RUNTIME}/third_party/xbrz/README.md": "xBRZ-README.md",
    f"{RUNTIME}/third_party/xxhash/LICENSE": "xxHash.txt",
    "tools/package/licenses/DearImGui.txt": "DearImGui.txt",
    "tools/package/licenses/SDL3.txt": "SDL3.txt",
}
PRIVATE_NOTE = (
    "This is for you only. It holds program code made from the game: do not "
    "share it or upload it."
)


class BundleError(RuntimeError):
    """A failure with a message for the player."""


def parse_args(argv):
    parser = argparse.ArgumentParser(
        prog="linux_local_bundle.sh",
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--iso",
        type=Path,
        metavar="FILE",
        help="your disc image. Without it: PSP_ISO, MGA_ISO, the disc of the last setup, or the "
        "disc of the folder that is replaced",
    )
    parser.add_argument(
        "--no-build",
        action="store_true",
        help="do not run setup; use the program that is already built",
    )
    parser.add_argument(
        "--build-dir",
        type=Path,
        metavar="DIR",
        help="use the finished build in this folder (includes --no-build)",
    )
    parser.add_argument(
        "--compiler",
        choices=("clang", "gcc"),
        default="clang",
        help="compiler for the build (default: clang)",
    )
    parser.add_argument(
        "--output",
        type=Path,
        metavar="DIR",
        default=ROOT / "dist" / APP,
        help="the folder to make (default: dist/mga-remaster in the source folder)",
    )
    parser.add_argument(
        "--copy-disc",
        action="store_true",
        help="put a copy of the disc image (192 MB) in the folder; otherwise the folder only "
        "remembers where your image is",
    )
    parser.add_argument(
        "--sdl3-lib",
        type=Path,
        metavar="FILE",
        help=f"the {SDL3} to include, when it is not found by itself",
    )
    entry = parser.add_mutually_exclusive_group()
    entry.add_argument(
        "--install",
        action="store_true",
        help="also add the game to your applications menu, with an icon from your disc",
    )
    entry.add_argument(
        "--uninstall",
        action="store_true",
        help="remove the menu entry and its icon, and do nothing else",
    )
    parser.add_argument(
        "--appimage",
        action="store_true",
        help="also make an AppImage beside the folder. Needs appimagetool, which this script "
        "never downloads; some versions of appimagetool download a small runtime file themselves",
    )
    parser.add_argument(
        "--appimagetool",
        metavar="FILE",
        default="appimagetool",
        help="the appimagetool program (default: the one on PATH)",
    )
    return parser.parse_args(argv)


# --- disc ------------------------------------------------------------------


def read_line(path):
    try:
        return path.read_text(encoding="utf-8").split("\n", 1)[0]
    except (OSError, UnicodeDecodeError):
        return ""


def find_disc(args, env, output, root=ROOT):
    """The player's disc image: what they name, else what is remembered."""
    for name, value in (
        ("--iso", args.iso),
        ("PSP_ISO", env.get("PSP_ISO")),
        ("MGA_ISO", env.get("MGA_ISO")),
    ):
        if value:
            disc = Path(value).expanduser()
            if not disc.is_file():
                raise BundleError(f"The disc image was not found: {disc} (from {name})")
            return disc.resolve()

    # Setup compares with the image it was given, which can be a .cso or .chd.
    generated = install.load_stamp(root).get("generated")
    source = generated.get("source") if isinstance(generated, dict) else None
    remembered = [
        source.get("path", "") if isinstance(source, dict) and not args.no_build else "",
        read_line(root / "config" / "mga_iso_path.txt"),
        read_line(output / DISC_PATH),
        str(output / DISC_COPY),
        str(root / "Metal Gear Acid (USA)" / "Metal Gear Acid (USA).iso"),
    ]
    for value in remembered:
        if value and Path(value).is_file():
            return Path(value).resolve()
    raise BundleError(
        "Your disc image was not found. Name it with --iso, for example:\n"
        '  tools/package/linux_local_bundle.sh --iso "/path/to/your disc.iso"'
    )


def check_disc(disc, root=ROOT):
    """A quick look; the game checks the whole image each time it starts."""
    with (root / "config" / "mga.toml").open("rb") as stream:
        expected = tomllib.load(stream)["disc"]["iso_size"]
    if discimage.image_kind(disc) != "iso":
        raise BundleError(
            f"{disc} is compressed. Run this script without --no-build once: "
            "setup converts it to an ISO."
        )
    actual = disc.stat().st_size
    if actual != expected:
        raise BundleError(
            f"{disc} is not the supported disc (USA, ULUS-10006 v1.00): it has "
            f"{actual} bytes, not {expected}."
        )


def run_setup(disc, compiler, root=ROOT):
    """Generate the code and build it; return the plain ISO setup settled on."""
    command = [
        sys.executable, str(root / "install.py"), "--linux",
        "--renderer", "vulkan", "--compiler", compiler, str(disc),
    ]
    if subprocess.run(command, cwd=root, check=False).returncode:
        raise BundleError("Setup failed; see the messages above. No folder was made.")
    return Path(read_line(root / "config" / "mga_iso_path.txt"))


# --- icon --------------------------------------------------------------------


def png_chunks(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG file")
    offset = 8
    while offset + 12 <= len(data):
        size, kind = struct.unpack_from(">I4s", data, offset)
        yield kind, data[offset + 8 : offset + 8 + size]
        offset += 12 + size


def read_png(data):
    """Decode a plain 8-bit RGB PNG, the kind on the disc: width, height, bytes."""
    header = None
    packed = b""
    for kind, body in png_chunks(data):
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            packed += body
    if header is None or header[2:] != (8, 2, 0, 0, 0):
        raise ValueError("not an 8-bit RGB PNG")
    width, height = header[:2]
    stride = width * 3
    raw = zlib.decompress(packed)
    if len(raw) != (stride + 1) * height:
        raise ValueError("damaged PNG")
    pixels = bytearray()
    above = bytearray(stride)
    for row in range(height):
        start = row * (stride + 1)
        mode = raw[start]
        line = bytearray(raw[start + 1 : start + 1 + stride])
        for i in range(stride):
            left = line[i - 3] if i >= 3 else 0
            up = above[i]
            corner = above[i - 3] if i >= 3 else 0
            if mode == 0:
                break
            if mode == 1:
                add = left
            elif mode == 2:
                add = up
            elif mode == 3:
                add = (left + up) // 2
            elif mode == 4:
                guess = left + up - corner
                # The nearest to the guess; on a tie, the first of left, up, corner.
                add = min((left, up, corner), key=lambda value: abs(guess - value))
            else:
                raise ValueError("damaged PNG")
            line[i] = (line[i] + add) & 0xFF
        pixels += line
        above = line
    return width, height, bytes(pixels)


def write_png(width, height, rgba):
    def chunk(kind, body):
        return (
            struct.pack(">I", len(body)) + kind + body
            + struct.pack(">I", zlib.crc32(kind + body))
        )

    rows = b"".join(
        b"\0" + rgba[row * width * 4 : (row + 1) * width * 4] for row in range(height)
    )
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        + chunk(b"tEXt", ICON_COMMENT)
        + chunk(b"IDAT", zlib.compress(rows, 9))
        + chunk(b"IEND", b"")
    )


def square_icon(png, size=ICON_SIZE):
    """Scale the disc's wide picture (bilinear) into a square one with clear edges.

    Desktops draw icons in a square; many stretch or drop one that is not.
    """
    width, height, rgb = read_png(png)
    scale = size / max(width, height)
    new_width, new_height = round(width * scale), round(height * scale)

    def steps(new, old):
        """For each new pixel: the two old ones it lies between, and how far along."""
        result = []
        for i in range(new):
            position = min(max((i + 0.5) * old / new - 0.5, 0), old - 1)
            first = int(position)
            result.append((first, min(first + 1, old - 1), position - first))
        return result

    columns = steps(new_width, width)
    canvas = bytearray(size * size * 4)
    left, top = (size - new_width) // 2, (size - new_height) // 2
    for y, (y0, y1, down) in enumerate(steps(new_height, height)):
        out = ((top + y) * size + left) * 4
        for x0, x1, right in columns:
            for c in range(3):
                upper = rgb[(y0 * width + x0) * 3 + c] * (1 - right)
                upper += rgb[(y0 * width + x1) * 3 + c] * right
                lower = rgb[(y1 * width + x0) * 3 + c] * (1 - right)
                lower += rgb[(y1 * width + x1) * 3 + c] * right
                canvas[out + c] = round(upper * (1 - down) + lower * down)
            canvas[out + 3] = 255
            out += 4
    return write_png(size, size, bytes(canvas))


def disc_icon(disc):
    try:
        with Iso(disc) as iso:
            return square_icon(iso.read("PSP_GAME/ICON0.PNG"))
    except (OSError, ValueError, struct.error, zlib.error) as error:
        raise BundleError(f"Cannot read the icon from {disc}: {error}") from error


# --- menu entry ------------------------------------------------------------


def exec_quote(path):
    """Quote a program path for Exec=, by the rules of the desktop entry specification."""
    quoted = "".join("\\" + c if c in '"`$\\' else c for c in str(path))
    quoted = '"' + quoted.replace("\\", "\\\\").replace("%", "%%") + '"'
    # GLib looks for the program before it turns %% back into %, and drops the entry.
    return f"env {quoted}" if "%" in quoted else quoted


def desktop_entry(program, icon, bundle):
    def text(value):
        return str(value).replace("\\", "\\\\")

    return "\n".join((
        "[Desktop Entry]",
        "Type=Application",
        "Version=1.0",
        "Name=Metal Gear Acid",
        "Comment=Built on this computer from your own disc",
        f"Exec={program}",
        f"Icon={text(icon)}",
        "Terminal=false",
        "Categories=Game;StrategyGame;",
        "StartupWMClass=mga",
        ENTRY_KEY + text(bundle),
        "",
    ))


def write_atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{os.getpid()}")
    try:
        temporary.write_bytes(data)
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def menu_files(env):
    """The menu entry and the icon in the player's own data folder."""
    base = env.get("XDG_DATA_HOME", "")
    if not os.path.isabs(base):  # the specification says to ignore a relative one
        base = os.path.join(env.get("HOME") or os.path.expanduser("~"), ".local", "share")
    size = f"{ICON_SIZE}x{ICON_SIZE}"
    return (
        Path(base) / "applications" / DESKTOP,
        Path(base) / "icons" / "hicolor" / size / "apps" / ICON,
    )


def check_menu_files(env):
    """Return the two paths; refuse when a file there was not made by this script."""
    entry, icon = menu_files(env)
    for path, mark in ((entry, ENTRY_KEY.encode()), (icon, ICON_COMMENT)):
        if path.is_symlink() or (path.exists() and not path.is_file()):
            raise BundleError(f"{path} was not made by this script. Move it away first.")
        if path.is_file() and mark not in path.read_bytes():
            raise BundleError(f"{path} was not made by this script. Move it away first.")
    return entry, icon


def refresh_icons(icon):
    # Desktops look at the time of the theme folder to see that an icon is new.
    try:
        os.utime(icon.parents[2])
    except OSError:
        pass


def install_menu(bundle, env):
    entry, icon = check_menu_files(env)
    write_atomic(icon, (bundle / ICON).read_bytes())
    refresh_icons(icon)
    write_atomic(
        entry, desktop_entry(exec_quote(bundle / "run.sh"), APP, bundle).encode()
    )
    print(f"Added the menu entry:\n  {entry}\n  {icon}")


def uninstall_menu(env):
    entry, icon = check_menu_files(env)
    found = [path for path in (entry, icon) if path.is_file()]
    for path in found:
        path.unlink()
        print(f"Removed {path}")
    if icon in found:
        refresh_icons(icon)
    if not found:
        print("There is no menu entry to remove.")


# --- the program and its libraries -----------------------------------------


def libraries(program):
    """What the system's loader finds for a program: {name: path or None}."""
    env = {k: v for k, v in os.environ.items() if k not in ("LD_LIBRARY_PATH", "LD_PRELOAD")}
    env["LC_ALL"] = "C"
    try:
        result = subprocess.run(
            ["ldd", str(program)], env=env, check=False, capture_output=True, text=True
        )
    except OSError as error:
        raise BundleError(f"Cannot start ldd: {error}") from error
    if result.returncode:
        detail = (result.stderr or result.stdout).strip()
        raise BundleError(f"{program} is not a program for this system: {detail}")
    found = {}
    for line in result.stdout.splitlines():
        name, arrow, target = line.strip().partition(" => ")
        if arrow:
            found[name] = (
                None if target.startswith("not found") else Path(target.rsplit(" (", 1)[0])
            )
    return found


def find_sdl3(build, supplied):
    """The SDL3 library the program was built with; None when it does not use SDL3."""
    if supplied is not None:
        if not supplied.is_file():
            raise BundleError(f"The SDL3 library was not found: {supplied}")
        return supplied
    needed = libraries(build / "mga")
    if SDL3 not in needed:
        return None

    def version(path):
        return [int(part) for part in path.name.split(".") if part.isdigit()]

    # The build copies the library beside the program, under its full version name.
    beside = sorted(build.glob(SDL3 + "*"), key=version)
    if beside:
        return beside[-1]
    if needed[SDL3] is not None:
        return needed[SDL3]
    raise BundleError(f"{SDL3} was not found. Name it with --sdl3-lib.")


def check_libraries(bundle):
    """Prove that the program in the folder uses the folder's own SDL3."""
    found = libraries(bundle / "bin" / "mga")
    missing = [name for name, path in found.items() if path is None]
    if missing:
        raise BundleError(f"Your system lacks libraries the game needs: {', '.join(missing)}")
    own = bundle / "bin" / SDL3
    if SDL3 in found and not (own.is_file() and own.samefile(found[SDL3])):
        raise BundleError(
            f"The game would use {found[SDL3]}, not the {SDL3} in the new folder."
        )


# --- the folder --------------------------------------------------------------


def files_in(folder):
    """All files below a folder, links included, as relative text paths."""
    return sorted(
        os.path.relpath(os.path.join(parent, name), folder)
        for parent, folders, names in os.walk(folder)
        for name in names + [f for f in folders if os.path.islink(os.path.join(parent, f))]
    )


def check_replaceable(output):
    """Refuse to replace anything but an earlier folder of ours with nothing added to it."""
    if not output.exists():
        return
    if output.is_dir():
        if not any(output.iterdir()):
            return
        try:
            marker = json.loads((output / MARKER).read_text(encoding="utf-8"))
            ours = set(marker["files"])
        except (OSError, ValueError, KeyError, TypeError):
            pass
        else:
            added = [name for name in files_in(output) if name not in ours]
            if not added:
                return
            shown = "\n  ".join(added[:5] + (["..."] if len(added) > 5 else []))
            raise BundleError(
                f"{output} holds files this script did not make. Move them out first:\n  {shown}"
            )
    raise BundleError(
        f"{output} was not made by this script, so it stays as it is. "
        "Choose another folder with --output."
    )


def link_or_copy(source, destination):
    try:
        os.link(source, destination)
    except OSError:
        shutil.copy2(source, destination)


def fill(staging, output, build, disc, args, root=ROOT):
    """Write the new folder's files; `output` is where it will be."""
    program = staging / "bin"
    program.mkdir()
    for name in BUILD_FILES:
        shutil.copy2(build / name, program / name)
    for name in BUILD_FOLDERS:
        shutil.copytree(build / name, program / name)
    sdl3 = find_sdl3(build, args.sdl3_lib)
    if sdl3 is not None:
        shutil.copy2(sdl3, program / SDL3)
    check_libraries(staging)

    (staging / "licenses").mkdir()
    for source, name in LICENSES.items():
        shutil.copyfile(root / source, staging / "licenses" / name)
    shutil.copyfile(PACKAGE / "linux_readme.txt", staging / "README.txt")
    shutil.copyfile(PACKAGE / "linux_run.sh", staging / "run.sh")
    (staging / "run.sh").chmod(0o755)

    (staging / ICON).write_bytes(disc_icon(disc))
    (staging / DESKTOP).write_text(
        desktop_entry(exec_quote(output / "run.sh"), output / ICON, output), encoding="utf-8"
    )

    copied = output / DISC_COPY
    if args.copy_disc or copied.is_file():
        (staging / DISC_COPY).parent.mkdir()
        if args.copy_disc and disc != copied:
            print("Copying the disc image")
            shutil.copyfile(disc, staging / DISC_COPY)
        else:
            # It may be the player's only one.
            print(f"Keeping the copy of the disc image in {copied.parent}")
            link_or_copy(copied, staging / DISC_COPY)
    if disc != copied:
        (staging / DISC_PATH).write_text(f"{disc}\n", encoding="utf-8")

    marker = {"format": 1, "files": sorted(files_in(staging) + [MARKER])}
    (staging / MARKER).write_text(json.dumps(marker, indent=1) + "\n", encoding="utf-8")


def exchange(first, second):
    """Swap two folders in one step (renameat2 with RENAME_EXCHANGE)."""
    at_fdcwd, rename_exchange = -100, 2
    libc = ctypes.CDLL(None, use_errno=True)
    if not hasattr(libc, "renameat2"):
        raise OSError(errno.ENOSYS, "renameat2 is not available")
    if libc.renameat2(
        at_fdcwd, os.fsencode(first), at_fdcwd, os.fsencode(second), rename_exchange
    ):
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code), str(second))


def publish(staging, output):
    """Put the finished folder in place. An earlier one ends up at `staging`."""
    check_replaceable(output)
    if not output.exists() or not any(output.iterdir()):
        os.rename(staging, output)
        return
    try:
        exchange(staging, output)
    except OSError as error:
        if error.errno not in (errno.ENOSYS, errno.EINVAL):
            raise
        # A filesystem without the one-step swap.
        old = staging.with_name(staging.name + ".old")
        os.rename(output, old)
        try:
            os.rename(staging, output)
        except OSError:
            os.rename(old, output)
            raise
        os.rename(old, staging)


def make_bundle(output, build, disc, args, root=ROOT):
    for name in (*BUILD_FILES, *BUILD_FOLDERS):
        if not (build / name).exists():
            raise BundleError(
                f"There is no finished build in {build}: {name} is missing. "
                "Run this script without --no-build."
            )
    output.parent.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(prefix=f".{output.name}.", dir=output.parent))
    try:
        staging.chmod(0o755)
        fill(staging, output, build, disc, args, root)
        publish(staging, output)
    finally:
        # Ours in every case: the unfinished new folder, or the checked old one.
        shutil.rmtree(staging, ignore_errors=True)


# --- AppImage ------------------------------------------------------------------


def find_appimagetool(name):
    tool = shutil.which(os.path.expanduser(name))
    if tool is None:
        raise BundleError(
            f"--appimage needs appimagetool, and {name} was not found. This script does not "
            "download it. Get it from https://github.com/AppImage/appimagetool, then put it on "
            "your PATH or name it with --appimagetool. The normal folder needs no such tool."
        )
    return os.path.abspath(tool)


def make_appimage(bundle, tool):
    machine = platform.machine()
    image = bundle.with_name(f"{bundle.name}-{machine}.AppImage")
    with tempfile.TemporaryDirectory(prefix=f".{bundle.name}.", dir=bundle.parent) as temporary:
        content = Path(temporary) / f"{APP}.AppDir"
        shutil.copytree(bundle, content, copy_function=link_or_copy)
        # Replaced, not rewritten: the files are links to the ones in the folder.
        write_atomic(content / DESKTOP, desktop_entry("run.sh", APP, bundle).encode())
        (content / "AppRun").symlink_to("run.sh")
        made = Path(temporary) / image.name
        result = subprocess.run(
            [tool, str(content), str(made)], env={**os.environ, "ARCH": machine}, check=False
        )
        if result.returncode or not made.is_file():
            raise BundleError(
                f"appimagetool failed (code {result.returncode}). The folder {bundle} is ready."
            )
        made.chmod(0o755)
        os.replace(made, image)
    return image


# --- main ----------------------------------------------------------------------


def run(args, env, root=ROOT):
    if args.uninstall:
        uninstall_menu(env)
        return
    args.no_build = args.no_build or args.build_dir is not None
    output = args.output.expanduser().resolve()
    # Everything that can be refused is refused before the long build.
    tool = find_appimagetool(args.appimagetool) if args.appimage else None
    check_replaceable(output)
    if args.install:
        check_menu_files(env)
    disc = find_disc(args, env, output, root)
    if any(ord(c) < 32 for c in f"{output}{disc}"):
        raise BundleError("A folder or file name with a line break or control character "
                          "cannot be used.")
    if args.no_build:
        check_disc(disc, root)
        build = (args.build_dir or root / "build" / f"linux-{args.compiler}-release")
        build = build.expanduser().resolve()
    else:
        disc = run_setup(disc, args.compiler, root)
        build = root / "build" / f"linux-{args.compiler}-release"

    make_bundle(output, build, disc, args, root)
    size = sum((output / name).lstat().st_size for name in files_in(output))
    print(f"\nThe game is ready ({size / 1e6:.0f} MB). Start it with:\n  {output / 'run.sh'}")
    if args.install:
        install_menu(output, env)
    if tool is not None:
        print(f"AppImage: {make_appimage(output, tool)}")
    print(f"\n{PRIVATE_NOTE}")


def main(argv=None):
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        run(args, os.environ)
    except (BundleError, OSError) as error:
        print(f"\nERROR: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\nStopped.", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
