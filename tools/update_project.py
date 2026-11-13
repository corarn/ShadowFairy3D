"""Visual Studio のプロジェクトに載せるファイルの一覧を、今あるファイルから作り直す。

ファイルを足したり消したりした後に、プロジェクトのフォルダで実行する:

    python tools\\update_project.py

やること
  - ShadowFairy3D.vcxproj の中の「ファイルの一覧」の部分を、src と shaders の中身で書き換える
  - ShadowFairy3D.vcxproj.filters を作り直す（ソリューション エクスプローラーで、フォルダと同じ形に見えるようにする）

シェーダー（.hlsl）は「ビルドしないファイル」として載せる。ゲームが起動するときに自分で読み込んでコンパイルするので、
Visual Studio にコンパイルさせると二重になり、しかも1ファイルに関数が複数あるのでエラーになるため。
"""
import io
import os
import uuid

PROJECT = "ShadowFairy3D.vcxproj"
BEGIN = "  <ItemGroup Label=\"Files\">"
END = "  </ItemGroup>"
NAMESPACE = uuid.UUID("5c1b0e6a-3d7f-4b52-9e11-7a0c3f2d9b41")


def collect(folder, extensions):
    """folder の下にある、指定した拡張子のファイルを、Windows の区切り文字の相対パスで返す。"""
    found = []
    for directory, _, names in os.walk(folder):
        for name in names:
            if os.path.splitext(name)[1].lower() in extensions:
                found.append(os.path.join(directory, name).replace("/", "\\"))
    return sorted(found, key=str.lower)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    os.chdir(root)

    items = [("ClCompile", path) for path in collect("src", {".cpp"})]
    items += [("ClInclude", path) for path in collect("src", {".h"})]
    items += [("None", path) for path in collect("shaders", {".hlsl", ".hlsli"})]

    # ---- vcxproj の一覧の部分だけを書き換える ----
    text = io.open(PROJECT, encoding="utf-8-sig").read().replace("\r\n", "\n")
    start = text.index(BEGIN)
    end = text.index(END, start) + len(END)
    lines = [BEGIN] + ['    <%s Include="%s" />' % item for item in items] + [END]
    text = text[:start] + "\n".join(lines) + text[end:]
    io.open(PROJECT, "w", encoding="utf-8-sig", newline="\r\n").write(text)

    # ---- filters を作り直す ----
    folders = set()
    for _, path in items:
        parts = path.split("\\")[:-1]
        for depth in range(1, len(parts) + 1):
            folders.add("\\".join(parts[:depth]))

    out = ['<?xml version="1.0" encoding="utf-8"?>',
           '<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">',
           "  <ItemGroup>"]
    for folder in sorted(folders, key=str.lower):
        # フォルダの名前から毎回同じ ID を作る。実行するたびに ID が変わると、git の差分がむだに増えるため
        out.append('    <Filter Include="%s">' % folder)
        out.append("      <UniqueIdentifier>{%s}</UniqueIdentifier>" % uuid.uuid5(NAMESPACE, folder))
        out.append("    </Filter>")
    out.append("  </ItemGroup>")
    out.append("  <ItemGroup>")
    for kind, path in items:
        out.append('    <%s Include="%s">' % (kind, path))
        out.append("      <Filter>%s</Filter>" % "\\".join(path.split("\\")[:-1]))
        out.append("    </%s>" % kind)
    out.append("  </ItemGroup>")
    out.append("</Project>")
    io.open(PROJECT + ".filters", "w", encoding="utf-8-sig", newline="\r\n").write("\n".join(out) + "\n")

    print("updated: %d source files, %d headers, %d shaders" % (
        sum(1 for kind, _ in items if kind == "ClCompile"),
        sum(1 for kind, _ in items if kind == "ClInclude"),
        sum(1 for kind, _ in items if kind == "None")))


if __name__ == "__main__":
    main()
