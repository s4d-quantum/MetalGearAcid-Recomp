import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import zlib


ROOT = Path(__file__).resolve().parents[2]
PACKAGE = ROOT / "tools" / "package"
SPEC = importlib.util.spec_from_file_location("mga_linux_bundle", PACKAGE / "linux_bundle.py")
bundle = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(bundle)

WIDTH, HEIGHT = 144, 80
FAKE_GAME = """#!/bin/sh
{ for a in "$@"; do printf 'arg=%s\\n' "$a"; done
  printf 'iso=%s\\nlog=%s\\ndata=%s\\n' "$PSP_ISO" "$SR_LOG_FILE" "$SR_DATA_DIR"; } >"$FAKE_OUT"
exit "${FAKE_CODE:-0}"
"""


def make_png(width, height, pixels, modes=(0,)):
    """An RGB PNG whose rows use the given filters in turn."""
    stride = width * 3
    raw = b""
    for y in range(height):
        row = pixels[y * stride : (y + 1) * stride]
        above = pixels[(y - 1) * stride : y * stride] if y else bytes(stride)
        mode = modes[y % len(modes)]
        raw += bytes([mode])
        for i in range(stride):
            a = row[i - 3] if i >= 3 else 0
            b = above[i]
            c = above[i - 3] if i >= 3 else 0
            p = a + b - c
            pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            paeth = a if pa <= pb and pa <= pc else b if pb <= pc else c
            raw += bytes([(row[i] - (0, a, b, (a + b) // 2, paeth)[mode]) & 0xFF])

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(
            ">I", zlib.crc32(kind + body))

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw))
        + chunk(b"IEND", b"")
    )


def make_iso(png):
    """A tiny ISO9660 image with PSP_GAME/ICON0.PNG and nothing else."""

    def record(name, sector, size, folder):
        body = struct.pack("<BxI4xI4x7xBxxI", 0, sector, size, 2 if folder else 0, 0)
        body = body[:32].ljust(32, b"\0") + bytes([len(name)]) + name
        body += b"\0" * (len(body) % 2)
        return bytes([len(body)]) + body[1:]

    descriptor = bytearray(2048)
    descriptor[:6] = b"\x01CD001"
    descriptor[156:190] = record(b"\0", 17, 2048, True)
    sectors = [
        bytes(descriptor),
        record(b"PSP_GAME", 18, 2048, True).ljust(2048, b"\0"),
        record(b"ICON0.PNG;1", 19, len(png), False).ljust(2048, b"\0"),
        png,
    ]
    return bytes(16 * 2048) + b"".join(sectors)


def fake_libraries(program):
    own = Path(program).parent / bundle.SDL3
    return {"libc.so.6": Path("/lib/libc.so.6"), bundle.SDL3: own if own.is_file() else None}


class BundleTestCase(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = Path(temp.name).resolve()
        self.root = self.temp / "source folder"
        for name in bundle.LICENSES:
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(f"licence {name}\n", encoding="utf-8")
        gradient = bytes(
            v for y in range(HEIGHT) for x in range(WIDTH) for v in (x, y, 200)
        )
        self.disc = self.temp / "my disc.iso"
        self.disc.write_bytes(make_iso(make_png(WIDTH, HEIGHT, gradient)))
        (self.root / "config").mkdir()
        (self.root / "config" / "mga.toml").write_text(
            f"[disc]\niso_size = {self.disc.stat().st_size}\n", encoding="utf-8"
        )
        self.build = self.root / "build" / "linux-clang-release"
        self.fill_build()
        self.output = self.temp / "my games" / "mga remaster"
        self.env = {"XDG_DATA_HOME": str(self.temp / "xdg"), "HOME": str(self.temp / "home")}
        patcher = mock.patch.object(bundle, "libraries", side_effect=fake_libraries)
        patcher.start()
        self.addCleanup(patcher.stop)

    def fill_build(self):
        self.build.mkdir(parents=True)
        (self.build / "mga").write_text(FAKE_GAME, encoding="utf-8")
        (self.build / "mga").chmod(0o755)
        (self.build / "mga_image.bin").write_bytes(b"image")
        (self.build / "libSDL3.so.0.4.9").write_bytes(b"old sdl")
        (self.build / "libSDL3.so.0.4.20").write_bytes(b"new sdl")
        (self.build / "libmga_game.a").write_bytes(b"not for the bundle")
        for name in bundle.BUILD_FOLDERS:
            (self.build / name / "sub").mkdir(parents=True)
            (self.build / name / "sub" / "file").write_text(name, encoding="utf-8")

    def make(self, *options, disc=True):
        """Run the script's main part; return what it printed."""
        argv = ["--no-build", "--output", str(self.output), *options]
        if disc:
            argv += ["--iso", str(self.disc)]
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            bundle.run(bundle.parse_args(argv), self.env, self.root)
        return printed.getvalue()

    def assertRefuses(self, text, *options, **kwargs):
        with self.assertRaises(bundle.BundleError) as caught:
            self.make(*options, **kwargs)
        self.assertIn(text, str(caught.exception))

    def leftovers(self):
        return sorted(p.name for p in self.output.parent.iterdir() if p != self.output)


class FolderTests(BundleTestCase):
    def test_folder_holds_what_the_game_needs_and_no_disc(self):
        printed = self.make()

        names = bundle.files_in(self.output)
        for name in (
            "run.sh", "README.txt", "disc-path.txt", "mga-remaster.desktop", "mga-remaster.png",
            "bin/mga", "bin/mga_image.bin", "bin/libSDL3.so.0", "bin/shaders/sub/file",
            "licenses/LICENSE", "licenses/SDL3.txt",
        ):
            self.assertIn(name, names)
        self.assertNotIn("bin/libmga_game.a", names)
        self.assertFalse([name for name in names if name.endswith(".iso")])
        self.assertEqual((self.output / "bin/libSDL3.so.0").read_bytes(), b"new sdl")
        self.assertEqual((self.output / "disc-path.txt").read_text(), f"{self.disc}\n")
        self.assertTrue(os.access(self.output / "run.sh", os.X_OK))
        self.assertIn("do not share", printed)
        self.assertIn("DO NOT SHARE", (self.output / "README.txt").read_text())
        self.assertEqual(self.leftovers(), [])

    def test_making_it_again_replaces_it(self):
        self.make()
        (self.build / "mga_image.bin").write_bytes(b"newer image")
        (self.build / "shaders" / "sub" / "file").rename(self.build / "shaders" / "renamed")

        self.make()

        self.assertEqual((self.output / "bin/mga_image.bin").read_bytes(), b"newer image")
        self.assertFalse((self.output / "bin/shaders/sub/file").exists())
        self.assertEqual(self.leftovers(), [])

    def test_replaces_without_the_one_step_swap(self):
        self.make()
        (self.build / "mga_image.bin").write_bytes(b"newer image")
        with mock.patch.object(bundle, "exchange", side_effect=OSError(38, "no renameat2")):
            self.make()
        self.assertEqual((self.output / "bin/mga_image.bin").read_bytes(), b"newer image")
        self.assertEqual(self.leftovers(), [])

    def test_refuses_a_folder_it_did_not_make(self):
        self.output.mkdir(parents=True)
        (self.output / "holiday.txt").write_text("mine")
        self.assertRefuses("was not made by this script")
        (self.output / bundle.MARKER).write_text("not json")
        self.assertRefuses("was not made by this script")
        self.assertEqual((self.output / "holiday.txt").read_text(), "mine")

    def test_refuses_a_file_and_accepts_an_empty_folder(self):
        self.output.parent.mkdir()
        self.output.write_text("mine")
        self.assertRefuses("was not made by this script")
        self.output.unlink()
        self.output.mkdir()
        self.make()
        self.assertTrue((self.output / "run.sh").is_file())

    def test_refuses_to_delete_files_the_player_added(self):
        self.make()
        (self.output / "bin" / "my notes.txt").write_text("mine")
        self.assertRefuses("my notes.txt")
        self.assertEqual((self.output / "bin" / "my notes.txt").read_text(), "mine")

    def test_a_failure_leaves_the_earlier_folder_alone(self):
        self.make()
        before = {n: (self.output / n).read_bytes() for n in bundle.files_in(self.output)}
        with mock.patch.object(bundle, "disc_icon", side_effect=bundle.BundleError("broken")):
            self.assertRefuses("broken")
        after = {n: (self.output / n).read_bytes() for n in bundle.files_in(self.output)}
        self.assertEqual(before, after)
        self.assertEqual(self.leftovers(), [])

    def test_unfinished_build_is_reported(self):
        shutil.rmtree(self.build / "font")
        self.assertRefuses("font is missing")
        self.assertFalse(self.output.exists())

    def test_refuses_when_the_loader_picks_another_sdl3(self):
        def elsewhere(program):
            return {bundle.SDL3: self.build / "libSDL3.so.0.4.9"}

        with mock.patch.object(bundle, "libraries", side_effect=elsewhere):
            self.assertRefuses("not the libSDL3.so.0 in the new folder")

    def test_reports_missing_system_libraries(self):
        def missing(program):
            return {**fake_libraries(program), "libvulkan.so.1": None}

        with mock.patch.object(bundle, "libraries", side_effect=missing):
            self.assertRefuses("libvulkan.so.1")

    def test_marker_lists_every_file(self):
        self.make("--copy-disc")
        marker = json.loads((self.output / bundle.MARKER).read_text())
        self.assertEqual(marker["files"], bundle.files_in(self.output))


class DiscTests(BundleTestCase):
    def test_copy_is_made_only_when_asked_and_then_kept(self):
        self.make("--copy-disc")
        copied = self.output / bundle.DISC_COPY
        self.assertEqual(copied.read_bytes(), self.disc.read_bytes())

        # The player deletes the original: the copy is the only one left.
        content = self.disc.read_bytes()
        self.disc.unlink()
        printed = self.make(disc=False)

        self.assertEqual(copied.read_bytes(), content)
        self.assertIn("Keeping the copy", printed)

    def test_the_disc_is_found_in_the_documented_order(self):
        other, third = self.temp / "other.iso", self.temp / "third.iso"
        for path in (other, third):
            path.write_bytes(b"x")
        remembered = self.root / "config" / "mga_iso_path.txt"
        remembered.write_text(f"{third}\n")

        def find(env, *options):
            args = bundle.parse_args(["--no-build", *options])
            return bundle.find_disc(args, env, self.output, self.root)

        env = {"PSP_ISO": str(other), "MGA_ISO": str(third)}
        self.assertEqual(find(env, "--iso", str(self.disc)), self.disc)
        self.assertEqual(find(env), other)
        self.assertEqual(find({"MGA_ISO": str(other)}), other)
        self.assertEqual(find({}), third)
        third.unlink()
        self.output.mkdir(parents=True)
        (self.output / "disc-path.txt").write_text(f"{self.disc}\n")
        self.assertEqual(find({}), self.disc)
        with self.assertRaisesRegex(bundle.BundleError, "from PSP_ISO"):
            find({"PSP_ISO": "/nowhere.iso"})

    def test_no_disc_says_what_to_do(self):
        self.assertRefuses("--iso", disc=False)

    def test_wrong_and_compressed_discs_are_refused(self):
        self.disc.write_bytes(self.disc.read_bytes() + b"x")
        self.assertRefuses("not the supported disc")
        self.disc.write_bytes(b"CISO" + bytes(100))
        self.assertRefuses("compressed")

    def test_line_breaks_in_names_are_refused(self):
        self.output = self.temp / "two\nlines"
        self.assertRefuses("line break")


class SetupTests(BundleTestCase):
    """The default way: setup first, then the folder."""

    def setUp(self):
        super().setUp()
        shutil.rmtree(self.build)

    def fake_setup(self, command, *, cwd, check):
        self.assertEqual(cwd, self.root)
        self.assertEqual(command[:2], [sys.executable, str(self.root / "install.py")])
        self.setup = bundle.install.parse_args(command[2:])
        if self.code == 0:
            self.fill_build()
            (self.root / "config" / "mga_iso_path.txt").write_text(f"{self.disc}\n")
        return subprocess.CompletedProcess(command, self.code)

    def make_with_setup(self, given, code=0):
        self.code = code
        args = bundle.parse_args(["--output", str(self.output), "--iso", str(given)])
        with (
            mock.patch.object(bundle.subprocess, "run", side_effect=self.fake_setup),
            contextlib.redirect_stdout(io.StringIO()),
        ):
            bundle.run(args, self.env, self.root)

    def test_setup_gets_linux_options_and_its_iso_is_used(self):
        compressed = self.temp / "disc.cso"
        compressed.write_bytes(b"CISO")
        self.make_with_setup(compressed)

        self.assertTrue(self.setup.linux)
        self.assertEqual(self.setup.renderer, "vulkan")
        self.assertEqual(self.setup.compiler, "clang")
        self.assertEqual(self.setup.iso, compressed)
        self.assertFalse(self.setup.no_build)
        self.assertEqual((self.output / "disc-path.txt").read_text(), f"{self.disc}\n")

    def test_the_disc_setup_was_given_is_used_again(self):
        compressed = self.temp / "disc.cso"
        compressed.write_bytes(b"CISO")
        bundle.install.save_stamp(
            self.root, {"version": 1, "generated": {"source": {"path": str(compressed)}}}
        )
        (self.root / "config" / "mga_iso_path.txt").write_text(f"{self.disc}\n")
        found = bundle.find_disc(bundle.parse_args([]), {}, self.output, self.root)
        self.assertEqual(found, compressed)

    def test_failed_setup_makes_no_folder(self):
        with self.assertRaisesRegex(bundle.BundleError, "Setup failed"):
            self.make_with_setup(self.disc, code=1)
        self.assertFalse(self.output.exists())


class IconTests(unittest.TestCase):
    def test_reads_every_row_filter(self):
        width, height = 7, 10
        pixels = bytes((i * 37 + i // 5) & 0xFF for i in range(width * height * 3))
        png = make_png(width, height, pixels, modes=(0, 1, 2, 3, 4))
        self.assertEqual(bundle.read_png(png), (width, height, pixels))

    def test_refuses_other_pictures(self):
        for data in (b"GIF89a", make_png(2, 2, bytes(12)).replace(b"\x08\x02\0\0\0", b"\x08\x06\0\0\0")):
            with self.assertRaises(ValueError):
                bundle.read_png(data)

    def test_icon_is_square_with_clear_bars(self):
        icon = bundle.square_icon(make_png(WIDTH, HEIGHT, bytes((10, 20, 30)) * (WIDTH * HEIGHT)))
        chunks = list(bundle.png_chunks(icon))
        size = bundle.ICON_SIZE
        self.assertEqual(struct.unpack(">IIBB", chunks[0][1][:10]), (size, size, 8, 6))
        raw = zlib.decompress(b"".join(body for kind, body in chunks if kind == b"IDAT"))

        def pixel(x, y):
            start = y * (size * 4 + 1) + 1 + x * 4
            return tuple(raw[start : start + 4])

        self.assertEqual(pixel(0, 0), (0, 0, 0, 0))
        self.assertEqual(pixel(128, 56), (0, 0, 0, 0))
        self.assertEqual(pixel(0, 57), (10, 20, 30, 255))
        self.assertEqual(pixel(255, 198), (10, 20, 30, 255))
        self.assertEqual(pixel(128, 199), (0, 0, 0, 0))


class MenuTests(BundleTestCase):
    def setUp(self):
        super().setUp()
        self.entry = self.temp / "xdg/applications/mga-remaster.desktop"
        self.icon = self.temp / "xdg/icons/hicolor/256x256/apps/mga-remaster.png"

    def uninstall(self):
        with contextlib.redirect_stdout(io.StringIO()):
            bundle.run(bundle.parse_args(["--uninstall"]), self.env, self.root)

    def test_quotes_program_paths(self):
        self.assertEqual(bundle.exec_quote("/a b/run.sh"), '"/a b/run.sh"')
        self.assertEqual(bundle.exec_quote("/50%/x"), 'env "/50%%/x"')
        self.assertEqual(bundle.exec_quote('/$a`"\\'), '"/\\\\$a\\\\`\\\\"\\\\\\\\"')

    def test_nothing_is_installed_by_default(self):
        self.make()
        self.assertFalse((self.temp / "xdg").exists())
        entry = (self.output / "mga-remaster.desktop").read_text()
        self.assertIn(f'Exec="{self.output}/run.sh"\n', entry)
        self.assertIn(f"Icon={self.output}/mga-remaster.png\n", entry)

    def test_install_and_uninstall_touch_two_files(self):
        self.make("--install")
        other = self.entry.with_name("other.desktop")
        other.write_text("mine")
        entry = self.entry.read_text()
        self.assertIn(f'Exec="{self.output}/run.sh"\n', entry)
        self.assertIn("Icon=mga-remaster\n", entry)
        self.assertEqual(self.icon.read_bytes(), (self.output / "mga-remaster.png").read_bytes())
        self.make("--install")

        self.uninstall()

        left = [p for p in (self.temp / "xdg").rglob("*") if p.is_file()]
        self.assertEqual(left, [other])
        self.assertTrue((self.output / "run.sh").is_file())
        self.uninstall()

    def test_keeps_files_of_others(self):
        self.entry.parent.mkdir(parents=True)
        self.entry.write_text("[Desktop Entry]\nName=Mine\n")
        self.assertRefuses("was not made by this script", "--install")
        self.assertFalse(self.output.exists())
        with self.assertRaises(bundle.BundleError):
            self.uninstall()
        self.assertEqual(self.entry.read_text(), "[Desktop Entry]\nName=Mine\n")

    def test_a_relative_data_folder_is_ignored(self):
        entry, _ = bundle.menu_files({"XDG_DATA_HOME": "relative", "HOME": "/home/me"})
        self.assertEqual(entry, Path("/home/me/.local/share/applications/mga-remaster.desktop"))

    @unittest.skipUnless(shutil.which("desktop-file-validate"), "needs desktop-file-validate")
    def test_entry_is_valid(self):
        self.make("--install")
        for path in (self.entry, self.output / "mga-remaster.desktop"):
            result = subprocess.run(
                ["desktop-file-validate", str(path)], capture_output=True, text=True
            )
            self.assertEqual((result.returncode, result.stdout), (0, ""))


class AppImageTests(BundleTestCase):
    def test_a_missing_tool_is_reported_before_anything_is_made(self):
        self.assertRefuses("does not download it", "--appimage", "--appimagetool", "/nowhere/tool")
        self.assertFalse(self.output.exists())

    def test_gives_the_tool_a_complete_folder(self):
        tool = self.temp / "appimagetool"
        tool.write_text(
            '#!/bin/sh\nset -e\ncd "$1"\n'
            "test -L AppRun -a -x AppRun -a -f mga-remaster.png -a -x bin/mga\n"
            "grep -q '^Exec=run.sh$' mga-remaster.desktop\n"
            'printf "%s" "$ARCH" >"$2"\n'
        )
        tool.chmod(0o755)
        self.make("--appimage", "--appimagetool", str(tool))

        machine = bundle.platform.machine()
        self.assertEqual(self.leftovers(), [f"mga remaster-{machine}.AppImage"])
        image = self.output.parent / self.leftovers()[0]
        self.assertEqual(image.read_text(), machine)
        self.assertTrue(os.access(image, os.X_OK))
        # The folder's own entry still has its full path.
        self.assertIn(f"{self.output}/run.sh", (self.output / "mga-remaster.desktop").read_text())


class StartScriptTests(BundleTestCase):
    def setUp(self):
        super().setUp()
        self.make()
        self.tools = self.temp / "tools"
        self.tools.mkdir()
        self.seen = self.temp / "seen"

    def start(self, *arguments, program=None, cwd=None, **env):
        # No DISPLAY unless a test gives one with a stand-in for zenity: no real dialogs.
        full = {
            "PATH": f"{self.tools}:/usr/bin:/bin",
            "HOME": str(self.temp / "home"),
            "FAKE_OUT": str(self.seen),
            **env,
        }
        self.seen.unlink(missing_ok=True)
        result = subprocess.run(
            [str(program or self.output / "run.sh"), *arguments],
            env=full, cwd=cwd or self.temp, stdin=subprocess.DEVNULL,
            capture_output=True, text=True,
        )
        lines = self.seen.read_text().splitlines() if self.seen.exists() else []
        self.args = [line[4:] for line in lines if line.startswith("arg=")]
        self.vars = dict(line.split("=", 1) for line in lines if not line.startswith("arg="))
        return result

    def fake_zenity(self):
        tool = self.tools / "zenity"
        tool.write_text(f'#!/bin/sh\nprintf "%s\\n" "$@" >"{self.temp}/dialog"\n')
        tool.chmod(0o755)
        return self.temp / "dialog"

    def test_starts_in_a_window_with_all_arguments(self):
        result = self.start("--turn-speed", "4", "a b", "")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.args, [
            "--boot", f"{self.output}/bin/mga_image.bin", "08804000", "0880432c", "none", "--gui",
            "--turn-speed", "4", "a b", "",
        ])
        self.assertEqual(self.vars["iso"], str(self.disc))

    def test_boot_address_is_the_configured_one(self):
        with (ROOT / "config" / "mga.toml").open("rb") as stream:
            module = bundle.tomllib.load(stream)["module"]
        self.assertIn(
            f" {module['base']:08x} {module['entry']:08x} none ",
            (PACKAGE / "linux_run.sh").read_text(),
        )

    def test_headless_arguments_go_through_unchanged(self):
        self.start("--headless", "--max-presents", "600")
        self.assertEqual(self.args, ["--headless", "--max-presents", "600"])

    def test_keeps_the_exit_code(self):
        self.assertEqual(self.start("--headless", FAKE_CODE="7").returncode, 7)
        self.assertEqual(self.start(FAKE_CODE="7").returncode, 7)
        self.fake_zenity()
        self.assertEqual(self.start(FAKE_CODE="7", DISPLAY=":fake").returncode, 7)

    def test_works_through_a_link(self):
        link = self.temp / "bin link"
        link.symlink_to(self.output / "run.sh")
        self.assertEqual(self.start(program=link, cwd="/").returncode, 0)
        self.assertEqual(self.args[1], f"{self.output}/bin/mga_image.bin")

    def test_works_after_the_folder_is_moved(self):
        moved = self.temp / "elsewhere"
        self.output.rename(moved)
        self.assertEqual(self.start(program=moved / "run.sh").returncode, 0)
        self.assertEqual(self.args[1], f"{moved}/bin/mga_image.bin")

    def test_disc_order(self):
        given, variable = self.temp / "given.iso", self.temp / "variable.iso"
        given.write_bytes(b"x")
        variable.write_bytes(b"x")
        self.start("--game", str(given), PSP_ISO=str(variable))
        self.assertEqual(self.vars["iso"], str(given))
        self.start(PSP_ISO=str(variable))
        self.assertEqual(self.vars["iso"], str(variable))
        copied = self.output / bundle.DISC_COPY
        copied.parent.mkdir()
        copied.write_bytes(b"x")
        self.start()
        self.assertEqual(self.vars["iso"], str(copied))

    def test_missing_disc_is_explained_and_logged(self):
        self.disc.unlink()
        result = self.start("--data-dir", str(self.temp / "data"))
        self.assertEqual(result.returncode, 2)
        self.assertFalse(self.seen.exists())
        for text in (result.stderr, (self.temp / "data/logs/mga.log").read_text()):
            self.assertIn(str(self.disc), text)
            self.assertIn("--game", text)

    def test_saves_need_no_disc(self):
        self.disc.unlink()
        self.assertEqual(self.start("--saves", "list").returncode, 0)
        self.assertEqual(self.args, ["--saves", "list"])

    def test_log_is_on_and_the_data_folder_is_left_to_the_game(self):
        self.start()
        self.assertEqual(
            self.vars["log"], f"{self.temp}/home/.local/share/mga-remaster/logs/mga.log"
        )
        self.assertEqual(self.vars["data"], "")
        self.start("--data-dir", "here")
        self.assertEqual(self.vars["log"], "here/logs/mga.log")
        self.start(SR_LOG="0")
        self.assertEqual(self.vars["log"], "")

    def test_errors_reach_a_player_without_a_terminal(self):
        dialog = self.fake_zenity()
        self.start(FAKE_CODE="3", DISPLAY=":fake")
        self.assertIn("code 3", dialog.read_text())
        self.assertIn("mga.log", dialog.read_text())
        dialog.unlink()
        self.start(DISPLAY=":fake")
        self.start("--headless", FAKE_CODE="3", DISPLAY=":fake")
        self.assertFalse(dialog.exists())
        self.disc.unlink()
        self.assertEqual(self.start(WAYLAND_DISPLAY="fake").returncode, 2)
        self.assertIn("Cannot find your", dialog.read_text())

    def test_help(self):
        result = self.start("--help")
        self.assertEqual(result.returncode, 0)
        self.assertIn("--game", result.stdout)
        self.assertFalse(self.seen.exists())


class ScriptTests(unittest.TestCase):
    def script(self, *arguments, **env):
        return subprocess.run(
            [str(PACKAGE / "linux_local_bundle.sh"), *arguments],
            cwd="/", env={**os.environ, **env}, capture_output=True, text=True,
        )

    def test_help_works_from_any_folder(self):
        result = self.script("--help")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--copy-disc", result.stdout)

    def test_uninstall_without_an_entry(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = self.script("--uninstall", XDG_DATA_HOME=temporary)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(os.listdir(temporary), [])

    def test_errors_give_exit_code_1(self):
        result = self.script("--no-build", "--iso", "/nowhere.iso")
        self.assertEqual(result.returncode, 1)
        self.assertIn("/nowhere.iso", result.stderr)

    def test_shell_scripts_parse(self):
        for name in ("linux_local_bundle.sh", "linux_run.sh"):
            result = subprocess.run(["bash", "-n", str(PACKAGE / name)], capture_output=True)
            self.assertEqual((result.returncode, result.stderr), (0, b""))

    @unittest.skipUnless(shutil.which("ldd"), "needs ldd")
    def test_reads_what_the_loader_finds(self):
        found = bundle.libraries(Path("/bin/sh"))
        self.assertTrue(found["libc.so.6"].is_file())
        with self.assertRaises(bundle.BundleError):
            bundle.libraries(PACKAGE / "linux_run.sh")

    @unittest.skipUnless(
        (ROOT / bundle.RUNTIME / "LICENSE").is_file(), "needs the runtime submodule"
    )
    def test_licence_files_exist(self):
        for name in bundle.LICENSES:
            self.assertTrue((ROOT / name).is_file(), name)


if __name__ == "__main__":
    unittest.main()
