#!/bin/sh
# 准备指定版本。已有目标标签时允许离线构建。
set -eu

if [ "$#" -ne 3 ]; then
    echo "usage: $0 <directory> <repository> <tag>" >&2
    exit 2
fi

CDS_DIR=$1
CDS_REPO=$2
CDS_TAG=$3
PATCH_DIR="$(cd "$(dirname "$0")" && pwd)/patches"

if [ ! -e "$CDS_DIR" ] || { [ -d "$CDS_DIR" ] && [ -z "$(ls -A "$CDS_DIR")" ]; }; then
    mkdir -p "$(dirname "$CDS_DIR")"
    git clone --no-local --branch "$CDS_TAG" "$CDS_REPO" "$CDS_DIR"
elif [ ! -e "$CDS_DIR/.git" ]; then
    echo "CDS 目录存在但不是可用的 Git 仓库：$CDS_DIR" >&2
    exit 1
fi

if ! git -C "$CDS_DIR" rev-parse --verify --quiet "refs/tags/$CDS_TAG^{commit}" >/dev/null; then
    git -C "$CDS_DIR" fetch "$CDS_REPO" "refs/tags/$CDS_TAG:refs/tags/$CDS_TAG"
fi
target=$(git -C "$CDS_DIR" rev-parse --verify "refs/tags/$CDS_TAG^{commit}")
if [ "$(git -C "$CDS_DIR" rev-parse HEAD)" != "$target" ]; then
    # 旧版已应用的颜色补丁会阻止切换 confc.h，仅撤销本项目添加的补丁。
    for patch in "$PATCH_DIR/cds-json-yaml-int64.patch" "$PATCH_DIR/cds-toml-int64.patch"; do
        if git -C "$CDS_DIR" apply --reverse --check "$patch" 2>/dev/null; then
            git -C "$CDS_DIR" apply --reverse "$patch"
        fi
    done
    git -C "$CDS_DIR" checkout --detach "$target"
fi
if [ ! -f "$CDS_DIR/cds.c" ]; then
    echo "CDS 标签 $CDS_TAG 中缺少 cds.c" >&2
    exit 1
fi

# v0.4.1 的配置整数仍使用 long，Windows 下需要 64 位才能容纳 RGBA。
for patch in "$PATCH_DIR/cds-toml-int64.patch" "$PATCH_DIR/cds-json-yaml-int64.patch"; do
    if ! git -C "$CDS_DIR" apply --reverse --check "$patch" 2>/dev/null; then
        git -C "$CDS_DIR" apply "$patch"
    fi
done
