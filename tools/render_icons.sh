#!/bin/sh
# 将默认主题的 SVG 图标按 64x64 导出为同名 PNG。
# 运行时优先由 SDL3_image 直接加载 SVG，PNG 只作为可选兼容回退。
set -eu
cd "$(dirname "$0")/.."

for svg in assets/default/icon/*.svg; do
    [ -e "$svg" ] || continue
    png=${svg%.svg}.png
    rsvg-convert -w 64 -h 64 -o "$png" "$svg"
    echo "rendered ${png}"
done
