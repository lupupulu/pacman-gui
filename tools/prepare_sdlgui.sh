#!/bin/sh
# 准备指定标签或完整提交哈希。已有目标版本时允许离线构建。只更新项目内的依赖副本，
# 不改动源仓库的工作区。
set -eu

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <directory> <tag-or-commit>" >&2
    exit 2
fi

dir=$1
ref=$2
repo=${SDLGUI_REPO:-}
if [ -z "$repo" ]; then
    sibling=$(cd "$(dirname "$0")/.." && pwd)/../sdlgui
    if [ -d "$sibling/.git" ]; then
        repo=$sibling
    else
        repo=https://github.com/lupupulu/sdlgui.git
    fi
fi

# git -C 会改变相对路径的基准目录。
if [ -d "$repo" ]; then
    repo=$(cd "$repo" && pwd)
fi

if [ ! -e "$dir" ] || { [ -d "$dir" ] && [ -z "$(ls -A "$dir")" ]; }; then
    git clone --no-local "$repo" "$dir"
elif [ ! -e "$dir/.git" ]; then
    echo "SDLGUI 目录不是独立 Git 仓库：$dir" >&2
    exit 1
fi

if printf '%s\n' "$ref" | grep -Eq '^[0-9a-f]{40}$'; then
    revision=$ref
    fetch=$ref
else
    revision="refs/tags/$ref"
    fetch="$revision:$revision"
fi
if ! git -C "$dir" rev-parse --verify --quiet "$revision^{commit}" >/dev/null; then
    git -C "$dir" fetch --no-tags "$repo" "$fetch"
fi
target=$(git -C "$dir" rev-parse --verify "$revision^{commit}")

changes=$(git -C "$dir" status --porcelain)
if [ -n "$changes" ]; then
    echo "SDLGUI 依赖副本有本地修改，无法切换版本：$dir" >&2
    exit 1
fi
if [ "$(git -C "$dir" rev-parse HEAD)" != "$target" ]; then
    git -C "$dir" checkout --detach "$target"
fi

if [ ! -f "$dir/src/sdlgui.c" ] || [ ! -f "$dir/src/sdlgui.h" ]; then
    echo "SDLGUI 版本 $ref 缺少 src 下的 SDLGUI 源文件：$dir" >&2
    exit 1
fi
