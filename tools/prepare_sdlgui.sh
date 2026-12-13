#!/bin/sh
# 每次构建都获取 dev。只更新项目内的依赖副本，不改动源仓库的工作区。
set -eu

dir=$1
repo=${SDLGUI_REPO:-https://github.com/lupupulu/sdlgui.git}

# git -C 会改变相对路径的基准目录。
if [ -d "$repo" ]; then
    repo=$(cd "$repo" && pwd)
fi

if [ ! -e "$dir" ] || { [ -d "$dir" ] && [ -z "$(ls -A "$dir")" ]; }; then
    git clone --no-local --single-branch --branch dev --no-tags "$repo" "$dir"
elif [ ! -e "$dir/.git" ]; then
    echo "SDLGUI 目录不是独立 Git 仓库：$dir" >&2
    exit 1
else
    changes=$(git -C "$dir" status --porcelain)
    if [ -n "$changes" ]; then
        echo "SDLGUI 依赖副本有本地修改，无法同步 dev：$dir" >&2
        exit 1
    fi
    if [ "$(git -C "$dir" remote get-url origin)" = "$repo" ]; then
        repo=origin
    fi
    git -C "$dir" fetch --no-tags "$repo" refs/heads/dev
    target=$(git -C "$dir" rev-parse --verify 'FETCH_HEAD^{commit}')
    if [ "$(git -C "$dir" rev-parse HEAD)" != "$target" ]; then
        if [ "$(git -C "$dir" branch --show-current)" = dev ] &&
            git -C "$dir" merge-base --is-ancestor HEAD "$target"; then
            git -C "$dir" merge --ff-only "$target"
        else
            # 上游重写历史时保留原有本地分支，直接使用本次获取的提交。
            git -C "$dir" checkout --detach "$target"
        fi
    fi
fi

if [ ! -f "$dir/src/sdlgui/sdlgui.c" ] || [ ! -f "$dir/src/sdlgui/sdlgui.h" ]; then
    echo "SDLGUI dev 缺少 src/sdlgui 源文件：$dir" >&2
    exit 1
fi
