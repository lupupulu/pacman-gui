"""隔离外部命令，验证 AUR 审核、提权与分包选择。"""
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import package_helper as helper


class CreditsTest(unittest.TestCase):
    def test_credits(self):
        header = b"# Author: Ada\n# Contributor: Bo\n# Contributor: Bo\n# Contributor: Cy\npkgname=demo\n# Author: ignored"
        with patch.object(helper, "urlopen", return_value=io.BytesIO(header)), \
                patch("sys.stdout", new_callable=io.StringIO) as out:
            helper.aur_credits("demo")
            self.assertEqual(out.getvalue(), "Author: Ada\nContributors: Bo, Cy\n")

    def test_missing_header(self):
        with patch.object(helper, "urlopen", side_effect=TimeoutError), \
                patch("sys.stdout", new_callable=io.StringIO) as out:
            helper.aur_credits("demo")
            self.assertEqual(out.getvalue(), "")


class UpgradeTest(unittest.TestCase):
    def setUp(self):
        self.foreign = subprocess.CompletedProcess([], 0, "demo 1\nlibdemo 1\nlocal 1\nsame 2\nold 3\nnext 1\n", "")
        self.rows = [{"Name": name, "PackageBase": base, "Version": "2"} for name, base in
                     (("demo", "suite"), ("libdemo", "suite"), ("same", "same"),
                      ("old", "old"), ("next", "next"))]
        for mock in (patch.object(helper.os, "geteuid", return_value=1000),
                     patch.object(helper.subprocess, "run", return_value=self.foreign),
                     patch.object(helper, "info", return_value=self.rows),
                     patch.object(helper, "output", side_effect=lambda args, cwd: str(int(args[1]) - int(args[2])))):
            mock.start()
            self.addCleanup(mock.stop)

    def test_upgrade_split(self):
        with patch.object(helper, "build", return_value=0) as build:
            self.assertEqual(helper.main("upgrade"), 0)
            self.assertEqual(build.call_count, 2)
            self.assertEqual(build.call_args_list[0].args,
                             ("suite", ["demo", "libdemo"], {"demo": "1", "libdemo": "1"}))
            self.assertEqual(build.call_args.args, ("next", ["next"], {"next": "1"}))

    def test_cancel_stops_queue(self):
        with patch.object(helper, "build", return_value=2) as build:
            self.assertEqual(helper.upgrade(), 2)
            build.assert_called_once()

    def test_empty_or_failed_query(self):
        self.foreign.returncode = 1
        self.foreign.stdout = ""
        self.assertEqual(helper.upgrade(), 0)
        self.foreign.stderr = "database unavailable"
        with self.assertRaises(subprocess.CalledProcessError):
            helper.upgrade()

    def test_incomplete_rpc(self):
        self.foreign.stdout = "".join(f"pkg{i} 1\n" for i in range(51))
        first = [{"Name": "pkg0", "PackageBase": "pkg0", "Version": "2"}]
        with patch.object(helper, "info", side_effect=[first, TimeoutError]), \
                patch.object(helper, "build") as build:
            with self.assertRaises(TimeoutError):
                helper.upgrade()
            build.assert_not_called()


class ReviewTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.cache = Path(tmp.name)
        self.script = b"pkgname=demo\n# $(touch SHOULD_NOT_RUN)\n" + b"# tail\n" * 6000
        self.calls = []
        self.mode = "accept"
        for mock in (patch.dict(os.environ, XDG_CACHE_HOME=tmp.name),
                     patch.object(helper.os, "geteuid", return_value=1000),
                     patch.object(helper, "info", return_value=[{"Name": "demo", "PackageBase": "suite"}]),
                     patch.object(helper, "output", side_effect=self.output),
                     patch.object(helper.subprocess, "run", side_effect=self.run_command)):
            mock.start()
            self.addCleanup(mock.stop)

    def output(self, args, cwd):
        if args[0] == "/usr/bin/git":
            return "a" * 40
        if args[0] == "/usr/bin/vercmp":
            return "0" if self.mode == "stale" else "1"
        self.assertEqual(args[:3], ["/usr/bin/pacman", "-Qp", "--"])
        return Path(args[-1]).name.split(".")[0] + " 1.0"

    def run_command(self, args, **kwargs):
        tool = Path(args[0]).name
        self.calls.append(tool)
        if tool == "git":
            self.assertEqual(args[-2], "https://aur.archlinux.org/suite.git")
            self.repo = Path(args[-1])
            self.repo.mkdir()
            (self.repo / "PKGBUILD").write_bytes(self.script)
            (self.repo / ".SRCINFO").write_text("pkgbase = suite\npkgname = demo\npkgname = other\n")
        elif tool == "zenity":
            self.assertIn(self.script, kwargs["input"])
            if self.mode == "tamper":
                (self.repo / "PKGBUILD").write_bytes(b"changed")
            return subprocess.CompletedProcess(args, int(self.mode == "cancel"))
        elif tool == "makepkg":
            self.assertEqual(kwargs["env"]["PACMAN_AUTH"], "/usr/bin/pkexec")
            self.assertNotIn("--install", args)
            for name in ("demo", "other"):
                (self.repo / (name + ".pkg.tar.zst")).touch()
        elif tool == "pkexec":
            self.assertEqual(args[1:3], ["/usr/bin/pacman", "-U"])
            selected = ["demo.pkg.tar.zst"]
            if self.mode == "split":
                selected.append("other.pkg.tar.zst")
            self.assertEqual([Path(arg).name for arg in args[5:]], selected)
        else:
            self.fail(args)
        return subprocess.CompletedProcess(args, 0)

    def test_cancel(self):
        self.mode = "cancel"
        self.assertEqual(helper.install("demo"), 2)
        self.assertEqual(self.calls, ["git", "zenity"])

    def test_changed(self):
        self.mode = "tamper"
        with self.assertRaises(ValueError):
            helper.install("demo")
        self.assertEqual(self.calls, ["git", "zenity"])

    def test_approved(self):
        self.assertEqual(helper.install("demo"), 0)
        self.assertEqual(self.calls, ["git", "zenity", "makepkg", "pkexec"])
        self.assertEqual(next(self.cache.rglob("PKGBUILD")).read_bytes(), self.script)

    def test_build_split_once(self):
        self.mode = "split"
        targets = {"demo": "0.9", "other": "0.9"}
        self.assertEqual(helper.build("suite", list(targets), targets), 0)
        self.assertEqual(self.calls, ["git", "zenity", "makepkg", "pkexec"])

    def test_reject_stale_archive(self):
        self.mode = "stale"
        with self.assertRaises(ValueError):
            helper.build("suite", ["demo"], {"demo": "1.0"})
        self.assertNotIn("pkexec", self.calls)

    def test_refuse_root_and_invalid_names(self):
        with patch.object(helper.os, "geteuid", return_value=0):
            with self.assertRaises(PermissionError):
                helper.install("demo")
        for name in ("../demo", "-S", "demo;id", "unknown"):
            with self.assertRaises(ValueError):
                helper.install(name)
        self.assertFalse(self.calls)


if __name__ == "__main__":
    unittest.main()
