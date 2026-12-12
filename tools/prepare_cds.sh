#!/bin/sh
# 准备 CDS 依赖：缺失时克隆，已有仓库时拉取，最后切换到指定标签。
set -eu

if [ "$#" -ne 3 ]; then
    echo "usage: $0 <directory> <repository> <tag>" >&2
    exit 2
fi

CDS_DIR=$1
CDS_REPO=$2
CDS_TAG=$3

if [ ! -e "$CDS_DIR" ]; then
    mkdir -p "$(dirname "$CDS_DIR")"
    git clone "$CDS_REPO" "$CDS_DIR"
elif [ -e "$CDS_DIR/.git" ]; then
    git -C "$CDS_DIR" fetch --tags "$CDS_REPO"
elif [ -d "$CDS_DIR" ] && [ -z "$(ls -A "$CDS_DIR")" ]; then
    git clone "$CDS_REPO" "$CDS_DIR"
else
    echo "CDS 目录存在但不是可用的 Git 仓库：$CDS_DIR" >&2
    exit 1
fi

if ! git -C "$CDS_DIR" rev-parse --verify --quiet "refs/tags/${CDS_TAG}^{commit}" >/dev/null; then
    echo "CDS 仓库中不存在标签：$CDS_TAG" >&2
    exit 1
fi

if [ ! -f "$CDS_DIR/cds.c" ]; then
    echo "CDS 标签 $CDS_TAG 中缺少 cds.c" >&2
    exit 1
fi

git -C "$CDS_DIR" checkout --detach "refs/tags/${CDS_TAG}"
