#!/usr/bin/env python3
"""把 assets 目录里的文件列表生成为 C 数组，供 Android 运行时解压使用。

Android 的 AAssetManager 只能按路径打开文件（SDL 的目录枚举拿不到 assets 根），
所以构建时把文件清单写进程序，启动时按清单逐个解压到内部存储。
"""
import argparse
import os


def c_string(text):
    out = []
    for ch in text:
        if ch in '\\"':
            out.append('\\' + ch)
        elif ch == '\n':
            out.append('\\n')
        else:
            out.append(ch)
    return '"' + ''.join(out) + '"'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', help='assets 目录')
    parser.add_argument('-o', '--output', required=True, help='输出的 C 文件')
    parser.add_argument('--symbol', required=True, help='数组符号名')
    args = parser.parse_args()

    root = args.assets
    files = []
    for dirpath, _dirnames, filenames in os.walk(root):
        for name in filenames:
            path = os.path.join(dirpath, name)
            files.append(os.path.relpath(path, root).replace(os.sep, '/'))
    files.sort()

    lines = ['/* 由 tools/gen_android_assets.py 生成，请勿手工修改。 */',
             '#include <stddef.h>', '']
    lines.append('const char *const %s[]={' % args.symbol)
    for item in files:
        lines.append('    %s,' % c_string(item))
    lines.append('    NULL')
    lines.append('};')
    lines.append('')

    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    with open(args.output, 'w', encoding='utf-8') as fp:
        fp.write('\n'.join(lines))
    print('generated %s (%d files)' % (args.output, len(files)))


if __name__ == '__main__':
    main()
