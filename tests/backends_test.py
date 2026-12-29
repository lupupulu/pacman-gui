"""用隔离的 PATH、Wine 前缀和 Android 清单验证后端，不调用真实包管理器。"""
import io
import os
import tarfile
from pathlib import Path
import subprocess
import tempfile

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    brew = root / "bin/brew"
    brew.parent.mkdir()
    brew.write_text(r"""#!/bin/sh
printf '%s|%s|%s\n' "$*" "$HOMEBREW_API_DOMAIN" "$PACMAN_TEST_VALUE" >> "$HOME/brew.log"
""")
    brew.chmod(0o755)
    flatpak = root / "flatpak"
    flatpak.write_text(r"""#!/bin/sh
case "$1" in
    update) printf '42%%\r'; printf '%s\n' "$*" >> "$HOME/actions" ;;
    list) printf 'org.example.App/x86_64/stable\tdemo\t1.0\n' ;;
    remotes) case "$*" in *--columns=name) printf 'flathub\n'; exit 0 ;; esac; printf 'demo\nignored\tno-enumerate\n' ;;
    remote-ls)
        printf '%s\n' "$*" >> "$HOME/queries"
        case "$*" in
            *ignored*) exit 1 ;;
            *--system*) exit 0 ;;
        esac
        printf 'app/org.example.App/x86_64/stable\tdemo\t2.0\tExisting\n'
        printf 'app/net.other.App/x86_64/stable\tdemo\t1.0\tOther\n'
        printf 'app/org.example.New/x86_64/beta\tdemo\t\tNew Tool\n' ;;
    *) printf '%s\n' "$*" >> "$HOME/actions" ;;
esac
""")
    flatpak.chmod(0o755)
    (root / "user.reg").write_text(r"""
[Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Hidden]
"DisplayName"="Hidden"
"SystemComponent"=dword:00000001
[Software\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Example]
"DisplayVersion"="1.0"
"DisplayName"="Wine \x793a\x4f8b"
""")
    packages = root / "waydroid/data/system/packages.list"
    packages.parent.mkdir(parents=True)
    packages.write_text("org.example.Mobile 10100 0\n")
    winget = root / "winget.exe"
    winget.write_text(r"""#!/bin/sh
case "$1" in
    list|search)
        printf 'Name        Id             Version\n------------------------------------\n'
        printf '示例 App    Demo.App       1.0\nBroken      Truncated…     2.0\n' ;;
    *) printf '%s\n' "$*" >> "$HOME/actions" ;;
esac
""")
    winget.chmod(0o755)
    msys = root / "usr/bin/pacman.exe"
    msys.parent.mkdir(parents=True)
    msys.write_text(r"""#!/bin/sh
case "$1" in
    -Q) printf 'bash 5.2-1\r\n' ;;
    *) printf '%s\n' "$*" >> "$HOME/actions" ;;
esac
""")
    msys.chmod(0o755)
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software",
               SDLGUI_THEME_PATH=str(Path("src/sdlgui/assets").resolve()), MSYS2_ROOT=tmp, HOME=tmp, WINEPREFIX=tmp, XDG_DATA_HOME=tmp, PATH=tmp)
    archive = root / "local package.pkg.tar"
    with tarfile.open(archive, "w") as out:
        data = b"pkgname = local-demo\npkgver = 1-1\narch = any\nsize = 0\n"
        info = tarfile.TarInfo(".PKGINFO")
        info.size = len(data)
        out.addfile(info, io.BytesIO(data))
    invalid = root / "invalid package.flatpak"
    invalid.write_bytes(b"not a package")
    env.update(TEST_ARCHIVE=str(archive), TEST_INVALID=str(invalid))
    env["PACMAN_TEST_MANAGERS"] = "1"
    env.pop("PACMAN_TEST_VALUE", None)
    subprocess.run(["./build/backends-test"], env=env, check=True, timeout=15)
    calls = (root / "brew.log").read_text().splitlines()
    first = ("--cellar", "list --versions --formula", "--caskroom", "list --versions --cask", "update")
    second = ("update", "upgrade", "search --formula demo", "search --cask demo", "outdated --verbose",
              "install --cask demo", "upgrade --cask demo", "uninstall --cask demo")
    assert calls == ([f"{cmd}|https://test.invalid|literal $(false) $HOME" for cmd in first]
                     + [f"{cmd}|https://test.invalid|second" for cmd in second])
    queries = (root / "queries").read_text().splitlines()
    assert any("--user" in q and "--updates" not in q for q in queries)
    assert not any("--system" in q and "--updates" not in q for q in queries)
    assert any("--system" in q and "--updates" in q for q in queries)
    config = root / ".config/pacman-gui"
    assert (config / "homebrew.ini").stat().st_mode & 0o777 == 0o600
    if (config / "aur.ini").exists():
        aur = (config / "aur.ini").read_text()
        assert "Timeout=37" in aur and "InstallDebug=1" in aur and "RemoveDebug=1" in aur
    assert (root / "actions").read_text().splitlines() == [
        f"install --user --bundle --noninteractive --no-related -- {invalid}",
        "update --appstream --noninteractive --system",
        "install --user --app --noninteractive -- demo app/org.example.New/x86_64/beta",
        "update --user --app --noninteractive -- app/org.example.App/x86_64/stable",
        "uninstall --system --app --noninteractive -- app/org.example.App/x86_64/stable",
        "install --system --app --noninteractive -- flathub app/com.qq.QQ/x86_64/stable",
        "install --user --app --noninteractive -- flathub app/com.qq.QQ/x86_64/stable",
        "update --appstream --noninteractive --system", "update --noninteractive --system",
        "-Sy --noconfirm", "-Syu --noconfirm",
        "source update --disable-interactivity", "source update --disable-interactivity",
        "upgrade --all --disable-interactivity",
        *[f"{action} --id Demo.App --exact --source winget --disable-interactivity --interactive"
          for action in ("install", "upgrade", "uninstall")],
    ]
