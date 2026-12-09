#!/usr/bin/env python3
"""从 assets/icon.svg 导出应用 PNG 图标。

运行 python3 tools/make_icon.py；需要 librsvg 的 rsvg-convert。
SVG 是唯一源文件，三个尺寸都直接从矢量渲染，避免反复缩放。
64px 用于兼容旧窗口图标，256px 用于桌面，1024px 用于 macOS ICNS。
运行时窗口图标已经由 SDL3_image 直接读取 SVG。
"""
from pathlib import Path
import shutil
import subprocess

ASSETS = Path(__file__).resolve().parent.parent / "assets"


def main():
    renderer = shutil.which("rsvg-convert")
    if renderer is None:
        raise SystemExit("需要 rsvg-convert，请先安装 librsvg。")
    source = ASSETS / "icon.svg"
    for size, name in ((256, "icon.png"), (64, "icon-64.png"), (1024, "icon-1024.png")):
        output = ASSETS / name
        subprocess.run([renderer, "--width", str(size), "--height", str(size),
                        "--output", str(output), str(source)], check=True)
        print(f"已生成 {output} {size}x{size}")


if __name__ == "__main__":
    main()
