"""使用隔离的进程替身验证 C 版 AUR 后端。"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def mock(tool, *args):
    home = Path.home()
    with (home / "calls").open("a") as log:
        print(json.dumps([tool, *args]), file=log)
    if tool == "/usr/bin/env" and "clone" in args:
        repo = Path(args[-1])
        (repo / ".git").mkdir()
        (repo / "PKGBUILD").write_text("pkgname=demo\n")
        (repo / ".SRCINFO").write_text(
            "pkgbase = demo\n\tpkgver = " + os.getenv("VERSION", "2") +
            "\n\tmakedepends = compiler>=1\n\tdepends = libc\npkgname = demo\n"
            "pkgname = extra\n\tdepends = other\n")
    elif tool == "/usr/bin/git":
        print("a" * 40)
    elif tool == "/usr/bin/pacman":
        if args[0] == "-T":
            assert "compiler>=1" in args and "libc" in args
            if os.getenv("SATISFIED"):
                return 0
            print("compiler>=1")
            return 127
        if args[0] == "-Qp":
            print(Path(args[-1]).read_text())
        else:
            raise AssertionError(args)
    elif tool == "/usr/bin/env" and args[0] == "-C":
        if os.getenv("LOCAL_BUILD"):
            assert Path(args[1]) == home / "local"
            if args[-1] == "--printsrcinfo":
                print("pkgbase = demo\npkgname = demo")
                return 0
            output = Path(args[2].removeprefix("PKGDEST="))
            (output / "demo.pkg.tar.zst").write_text("demo 1")
            return 0
        repo = Path(args[1])
        assert repo == home / ".cache/pacman-gui/demo"
        assert args[2:] == ("PKGDEST=" + str(repo), "/usr/bin/makepkg", "--noconfirm")
        for name in ("demo", "extra", "demo-debug"):
            (repo / (name + ".pkg.tar.zst")).write_text(name + " " + os.getenv("VERSION", "2"))
    elif tool == "/usr/bin/pkexec":
        assert args[0] == "/usr/bin/pacman"
        if args[1] == "-S":
            assert args[-2:] == ("--", "compiler")
            return int(os.getenv("DENY", "0"))
        assert args[1] == "-U"
        return int(os.getenv("DENY_INSTALL", "0"))
    elif tool == "/usr/bin/rm":
        if os.getenv("LOCAL_BUILD"):
            assert Path(args[-1]).parent == Path("/tmp") and Path(args[-1]).name.startswith("pacman-gui-")
        else:
            assert Path(args[-1]).parent == home / ".cache/pacman-gui"
        shutil.rmtree(args[-1])
    else:
        raise AssertionError((tool, args))
    return 0


class AurTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.repo = self.home / ".cache/pacman-gui/demo"
        self.log = self.home / "calls"

    def action(self, *args, status=1, **options):
        self.log.write_text("")
        rows = [dict(Name=n, PackageBase="demo", Version="2")
                for n in (["demo"] if args else ["demo", "extra"])]
        env = dict(os.environ, HOME=str(self.home), RPC=json.dumps(dict(results=rows)))
        env.update(SDL_VIDEO_DRIVER="offscreen", SDL_RENDER_DRIVER="software")
        env.update(options)
        result = subprocess.run(["build/aur-test", *args], env=env, timeout=15)
        self.assertEqual(result.returncode, status, self.log.read_text())
        return [json.loads(line) for line in self.log.read_text().splitlines()]

    def test_local_build(self):
        script = self.home / "local/PKGBUILD"
        script.parent.mkdir()
        script.write_text("pkgname=demo\n")
        self.assertFalse(self.action(str(script), LOCAL_BUILD="1", CHOICE="cancel", status=255))
        calls = self.action(str(script), LOCAL_BUILD="1")
        self.assertIn("--printsrcinfo", calls[0])
        self.assertIn("--noconfirm", calls[1])
        self.assertIn("-Qp", calls[2])
        self.assertIn("-U", calls[3])
        self.assertEqual(calls[2][-1], calls[3][-1])
        self.assertFalse(Path(calls[2][-1]).exists())

    def test_debug(self):
        directory = self.home / ".config/pacman-gui"
        directory.mkdir(parents=True)
        config = directory / "aur.ini"
        config.write_text("[settings]\nInstallDebug=1\n")
        self.assertCountEqual(self.action("demo")[-1][5:], [
            str(self.repo / (name + ".pkg.tar.zst")) for name in ("demo", "demo-debug")])
        config.write_text("[settings]\nInstallDebug=0\n")
        calls = self.action("demo")
        install = next(c for c in calls if "-U" in c)
        self.assertEqual(install[5:], [str(self.repo / "demo.pkg.tar.zst")])

    def test_settings(self):
        directory = self.home / ".config/pacman-gui"
        directory.mkdir(parents=True)
        (directory / "aur.ini").write_text(
            "[settings]\nApiURL=https://api.invalid/\nGitURL=https://git.invalid/\nTimeout=37\n")
        self.action("details", TEST_AUR_CONFIG="1")
        calls = self.action("demo", TEST_AUR_CONFIG="1")
        self.assertIn("https://git.invalid/demo.git", next(c for c in calls if "clone" in c))

    def test_metadata(self):
        self.action("details")
        for name in (".", "..", "../demo", "-demo"):
            self.assertFalse(self.action(name, status=0))
        self.assertFalse(self.action("demo", status=0, MOCK_ROOT="1"))
        self.assertFalse(self.action("demo", status=0, RPC="{}"))
        self.assertFalse(self.action("demo", status=0, RPC="invalid"))

    def test_local_details(self):
        self.repo.mkdir(parents=True)
        info = self.repo / ".SRCINFO"
        info.write_text("pkgbase = base\npkgver = 3\npkgrel = 2\nepoch = 1\n"
                        "depends = libc\npkgname = demo\npkgdesc = Local package\n"
                        "depends = python\npkgname = extra\ndepends = unrelated\n")
        self.action("details")
        script = self.repo / "PKGBUILD"
        script.write_text("# Author: Local\npkgver=4\npkgdesc='Script only'\ntouch $HOME/executed\n")

        def details():
            result = subprocess.run(["build/aur-test", "details"], capture_output=True, text=True,
                                    env=dict(os.environ, HOME=str(self.home), OFFLINE="1"), timeout=5)
            self.assertEqual(result.returncode, 1, result.stderr)
            self.assertFalse((self.home / "executed").exists())
            return result.stdout

        text = details()
        self.assertIn("Author: Local", text)
        self.assertIn("Description: Local package", text)
        self.assertIn("Version: 1:3-2", text)
        self.assertIn("Depends On: libc, python", text)
        self.assertNotIn("unrelated", text)
        info.unlink()
        self.assertIn("Description: Script only", details())
        self.assertIn("Version: 4", details())
        (self.repo / ".git").mkdir()
        (self.repo / ".git/pacman-gui.json").write_text('{"archives":{"demo":{}}}')
        self.repo.rename(self.repo.with_name("extra"))
        self.assertIn("Author: Local", details())

    def test_cache(self):
        calls = self.action("demo")
        self.assertEqual([c[2] for c in calls if c[0].endswith("pkexec")], ["-S", "-U"])
        self.assertEqual(calls[-1][5:], [str(self.repo / "demo.pkg.tar.zst")])
        calls = self.action("demo")
        self.assertIn("clone", calls[0])
        self.assertFalse(any("-C" in c and c[0].endswith("env") for c in calls))
        self.assertEqual([c[2] for c in calls if c[0].endswith("pkexec")], ["-U"])
        archive = self.repo / "demo.pkg.tar.zst"
        for reason in ("update", "missing", "damaged"):
            if reason == "missing":
                archive.unlink()
            elif reason == "damaged":
                archive.write_text("demo 9")
            calls = self.action("demo", VERSION="3")
            self.assertTrue(any("/usr/bin/makepkg" in c for c in calls))

    def test_cancel(self):
        for opts, status in [({"CHOICE": "cancel"}, 255), ({"CHANGE": "1"}, 0), ({"DENY": "126"}, 255)]:
            calls = self.action("demo", status=status, **opts)
            self.assertFalse(any("/usr/bin/makepkg" in c or "-U" in c for c in calls))

    def test_split(self):
        calls = self.action()
        self.assertEqual(sum("/usr/bin/makepkg" in c for c in calls), 1)
        self.assertEqual(len(calls[-1][5:]), 2)
        calls = self.action(VERSION="1", status=0)
        self.assertFalse(any("-U" in c for c in calls))

    def test_satisfied(self):
        calls = self.action("demo", SATISFIED="1")
        self.assertTrue(any("/usr/bin/makepkg" in c for c in calls))
        self.assertEqual([c[2] for c in calls if c[0].endswith("pkexec")], ["-U"])

    def test_install_denied(self):
        calls = self.action("demo", SATISFIED="1", DENY_INSTALL="126", status=255)
        self.assertEqual([c[2] for c in calls if c[0].endswith("pkexec")], ["-U"])

    def test_close(self):
        for choice in ("close", "escape", "quit"):
            calls = self.action("demo", status=255, CHOICE=choice)
            self.assertFalse(any("/usr/bin/makepkg" in c or c[0].endswith("pkexec") for c in calls))


if __name__ == "__main__":
    if sys.argv[1:2] == ["mock"]:
        sys.exit(mock(*sys.argv[2:]))
    unittest.main()
