"""Linux 软件源助手。由程序内嵌，以普通用户运行，标准输出只传递数据。"""
import datetime
import hashlib
import html
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen

AUR = "https://aur.archlinux.org"
FLATHUB = "https://flathub.org/api/v2"
NAME = re.compile(r"[a-zA-Z0-9@_+][a-zA-Z0-9@._+-]*")


def fetch(url):
    request = Request(url, headers={"User-Agent": "pacman-gui/0.1"})
    with urlopen(request, timeout=12) as response:
        data = response.read(8 * 1024 * 1024 + 1)
    if len(data) > 8 * 1024 * 1024:
        raise ValueError("response too large")
    return json.loads(data)


def clean(value):
    if isinstance(value, list):
        value = ", ".join(map(str, value))
    return " ".join(str(value).split())


def field(key, value):
    if value is not None and value != "" and value != []:
        print(key, clean(value), sep="\t")


def info(names):
    query = urlencode({"arg[]": names}, doseq=True)
    return fetch(AUR + "/rpc/v5/info?" + query)["results"]


def lookup(name):
    if not NAME.fullmatch(name):
        raise ValueError("invalid package name")
    pkg = next((p for p in info([name]) if p["Name"] == name), None)
    if not pkg or not NAME.fullmatch(pkg["PackageBase"]):
        raise ValueError("package not found in AUR")
    return pkg


def aur_credits(base):
    # RPC 不提供历史贡献者。只读 PKGBUILD 开头的注释，不加载或执行脚本。
    url = AUR + "/cgit/aur.git/plain/PKGBUILD?" + urlencode({"h": base})
    try:
        with urlopen(url, timeout=4) as response:
            header = response.read(16384).decode("utf-8", "replace")
    except OSError:
        return
    credits = {"author": [], "contributor": []}
    for line in header.splitlines():
        if not line.strip():
            continue
        if not line.lstrip().startswith("#"):
            break
        match = re.match(r"\s*#\s*(author|contributor)\s*:\s*(.+)", line, re.I)
        if match:
            values = credits[match[1].lower()]
            person = clean(match[2])
            if person and person not in values:
                values.append(person)
    for key, label in (("author", "Author"), ("contributor", "Contributors")):
        if credits[key]:
            print(label + ": " + clean(credits[key]))


def aur_details(name):
    pkg = lookup(name)
    for key in ("Version", "PackageBase", "Description", "URL", "License", "Maintainer",
                "Submitter", "NumVotes", "Popularity", "FirstSubmitted", "LastModified",
                "OutOfDate", "Depends", "MakeDepends", "CheckDepends", "OptDepends",
                "Provides", "Conflicts", "Replaces", "Keywords"):
        value = pkg.get(key)
        if value and key in ("FirstSubmitted", "LastModified", "OutOfDate"):
            value = datetime.datetime.fromtimestamp(value, datetime.timezone.utc).date()
        labels = {"License": "Licenses", "Depends": "Depends On", "OptDepends": "Optional Deps",
                  "Conflicts": "Conflicts With"}
        if value is not None and value != []:
            print(labels.get(key, key) + ": " + clean(value))
    print("Git: " + AUR + "/" + pkg["PackageBase"] + ".git")
    aur_credits(pkg["PackageBase"])


def media(key, url):
    # 仅接收 Flathub 托管的小型 PNG。图片缺失不影响文字详情。
    if not isinstance(url, str) or not url.startswith("https://dl.flathub.org/media/"):
        return
    try:
        with urlopen(url, timeout=4) as response:
            raw = response.read(2 * 1024 * 1024 + 1)
    except OSError:
        return
    if len(raw) < 24 or len(raw) > 2 * 1024 * 1024 or not raw.startswith(b"\x89PNG\r\n\x1a\n"):
        return
    w, h = struct.unpack(">II", raw[16:24])
    if 0 < w <= 2048 and 0 < h <= 2048:
        print(key, raw.hex(), sep="\t")


def flathub_details(app):
    data = fetch(FLATHUB + "/appstream/" + quote(app, safe=""))
    for key in ("name", "developer_name", "contributors", "summary", "project_license", "runtime", "categories"):
        field(key, data.get(key))
    description = data.get("description") or ""
    field("description", html.unescape(re.sub("<[^>]+>", " ", description)))
    field("homepage", (data.get("urls") or {}).get("homepage"))
    for release in (data.get("releases") or [])[:2]:
        field("release", release.get("version"))
        field("changes", html.unescape(re.sub("<[^>]+>", " ", release.get("description") or "")))
    try:
        sizes = fetch(FLATHUB + "/summary/" + quote(app, safe=""))
    except (OSError, ValueError):
        sizes = {}
    meta = sizes.get("metadata") or {}
    field("runtime", meta.get("runtime"))
    for key, value in (meta.get("permissions") or {}).items():
        if isinstance(value, list):
            field("permission", key + ": " + clean(value))
    field("arches", sizes.get("arches"))
    field("branch", sizes.get("branch"))
    for key in ("download_size", "installed_size"):
        if isinstance(sizes.get(key), int):
            field(key, "%.1f MiB" % (sizes[key] / 1048576))

    media("icon", data.get("icon"))
    for shot in (data.get("screenshots") or [])[:1]:
        choices = [im for im in shot.get("sizes", []) if str(im.get("width")).isdigit()]
        if choices:
            media("preview", min(choices, key=lambda im: abs(int(im["width"]) - 752)).get("src"))


def output(args, cwd):
    return subprocess.check_output(args, cwd=cwd, text=True, timeout=60).strip()


def review(repo, names, revision):
    script = repo / "PKGBUILD"
    metadata = repo / ".SRCINFO"
    if any(f.is_symlink() or not f.is_file() for f in (script, metadata)):
        raise ValueError("invalid PKGBUILD or .SRCINFO")
    raw = script.read_bytes()
    src = metadata.read_text()
    if not set(names).issubset(re.findall(r"^\s*pkgname\s*=\s*(\S+)", src, re.M)):
        raise ValueError("package missing from .SRCINFO")
    text = raw.decode()
    if not text.strip() or "\0" in text:
        raise ValueError("invalid PKGBUILD")
    digest = hashlib.sha256(raw).hexdigest()
    preview = f"{', '.join(names)} @ {revision}\nSHA256: {digest}\n\nPKGBUILD\n{text}\n\n.SRCINFO\n{src}"
    result = subprocess.run(["/usr/bin/zenity", "--text-info", "--width=900", "--height=720",
                             "--title=Review AUR build scripts", "--font=Monospace 11",
                             "--checkbox=I trust this package and its build and installation scripts",
                             "--ok-label=Build and install", "--cancel-label=Cancel"],
                            input=preview.encode())
    if result.returncode:
        return False
    if script.is_symlink() or script.read_bytes() != raw or metadata.read_text() != src:
        raise ValueError("reviewed files changed")
    cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache")
    history = cache / "pacman-gui" / "aur" / names[0] / revision
    history.mkdir(mode=0o700, parents=True, exist_ok=True)
    for key, value in (("PKGBUILD", raw), (".SRCINFO", src.encode())):
        with tempfile.NamedTemporaryFile(dir=history, delete=False) as tmp:
            tmp.write(value)
        os.replace(tmp.name, history / key)
    return True


def install(name):
    if os.geteuid() == 0:
        raise PermissionError("AUR builds must run as a normal user")
    return build(lookup(name)["PackageBase"], [name])


def upgrade():
    if os.geteuid() == 0:
        raise PermissionError("AUR builds must run as a normal user")
    result = subprocess.run(["/usr/bin/pacman", "-Qm", "--color", "never"],
                            capture_output=True, text=True, timeout=60)
    if result.returncode == 1 and not result.stdout and not result.stderr:
        return 0
    result.check_returncode()
    installed = dict(line.split() for line in result.stdout.splitlines() if line.strip())
    names = [name for name in installed if NAME.fullmatch(name)]
    groups = {}
    # 先完成所有查询，避免 RPC 中途失败时只升级一部分。
    for start in range(0, len(names), 50):
        batch = names[start:start + 50]
        for pkg in info(batch):
            name, base = pkg["Name"], pkg["PackageBase"]
            if name not in batch or not NAME.fullmatch(base):
                raise ValueError("invalid AUR package")
            if int(output(["/usr/bin/vercmp", pkg["Version"], installed[name]], None)) > 0:
                groups.setdefault(base, {})[name] = installed[name]
    for base, targets in groups.items():
        status = build(base, list(targets), targets)
        if status:
            return status
    return 0


def build(base, names, installed=None):
    with tempfile.TemporaryDirectory(prefix="pacman-gui-aur-") as work:
        repo = Path(work) / "source"
        subprocess.run(["/usr/bin/git", "-c", "core.hooksPath=/dev/null", "clone", "--depth=1",
                        "--", AUR + "/" + base + ".git", str(repo)], check=True, timeout=120,
                       env=dict(os.environ, GIT_TERMINAL_PROMPT="0"))
        revision = output(["/usr/bin/git", "rev-parse", "HEAD"], repo)
        if not re.fullmatch("[0-9a-f]{40,64}", revision):
            raise ValueError("invalid revision")
        if not review(repo, names, revision):
            return 2
        # 不让 makepkg 自行选择 sudo。仅将 pacman 事务交给图形授权代理。
        env = dict(os.environ, PACMAN_AUTH="/usr/bin/pkexec", PKGDEST=str(repo))
        subprocess.run(["/usr/bin/makepkg", "--syncdeps", "--noconfirm"], cwd=repo,
                       check=True, env=env, stdin=subprocess.DEVNULL)
        # split package 只安装用户选中的产物，不能把同目录的任意文件交给 root。
        matches = {}
        for path in repo.glob("*.pkg.tar.*"):
            if path.is_symlink() or not path.is_file() or path.suffix == ".sig":
                continue
            name, version = output(["/usr/bin/pacman", "-Qp", "--", str(path)], repo).split()
            if name not in names:
                continue
            if name in matches:
                raise ValueError("duplicate package archive")
            if installed and int(output(["/usr/bin/vercmp", version, installed[name]], None)) <= 0:
                raise ValueError("built package is not newer: " + name)
            matches[name] = str(path)
        if set(matches) != set(names):
            raise ValueError("missing package archive")
        subprocess.run(["/usr/bin/pkexec", "/usr/bin/pacman", "-U", "--noconfirm", "--",
                        *(matches[name] for name in names)], check=True)
    return 0


def main(command, *args):
    if command == "install":
        return install(*args)
    if command == "upgrade":
        return upgrade()
    if command == "aur":
        aur_details(*args)
    elif command == "flathub":
        flathub_details(*args)
    elif command in ("search", "updates"):
        if command == "search":
            rows = fetch(AUR + "/rpc/v5/search/" + quote(args[0], safe="") + "?by=name-desc")["results"]
        else:
            rows = info(args)
        for row in rows:
            print(clean(row["Name"]), clean(row["Version"]), clean(row.get("Description") or "-"), sep="\t")
    else:
        raise ValueError("unknown operation")


if __name__ == "__main__":
    try:
        sys.exit(main(*sys.argv[1:]))
    except Exception as err:
        print(err, file=sys.stderr)
        if sys.argv[1] in ("install", "upgrade"):
            subprocess.run(["/usr/bin/zenity", "--error", "--no-markup", "--text=" + str(err)])
        sys.exit(1)
