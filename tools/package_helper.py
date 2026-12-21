"""Linux 软件源助手。由程序内嵌，以普通用户运行，标准输出只传递数据。"""
import html
import json
import re
import struct
import sys
from urllib.parse import quote
from urllib.request import Request, urlopen

FLATHUB = "https://flathub.org/api/v2"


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


def main(command, *args):
    if command != "flathub":
        raise ValueError("unknown operation")
    flathub_details(*args)


if __name__ == "__main__":
    try:
        main(*sys.argv[1:])
    except Exception as err:
        print(err, file=sys.stderr)
        sys.exit(1)
