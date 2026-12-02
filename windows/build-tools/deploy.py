#!/usr/bin/env python3
"""Mac stand-in for Qt's windeployqt (which only runs on Windows).

Copies the four cross-compiled .exe files plus everything they need from the
Windows Qt kit into one folder, so the apps run on a PC with nothing installed.
Usage: deploy.py <qt-win dir> <out dir> <app.exe> [<app.exe> ...]
"""
import os, re, shutil, subprocess, sys

OBJDUMP = "x86_64-w64-mingw32-objdump"
# QML modules the apps use (QtQuick, Controls with the Fusion style, Layouts) and what they pull in.
QML_MODULES = [
    "QtQml", "QtQml/Base", "QtQml/Models", "QtQml/WorkerScript",
    "QtQuick", "QtQuick/Window", "QtQuick/Layouts", "QtQuick/Templates", "QtQuick/Shapes", "QtQuick/Effects",
    "QtQuick/Controls", "QtQuick/Controls/impl",
    "QtQuick/Controls/Basic", "QtQuick/Controls/Basic/impl",
    "QtQuick/Controls/Fusion", "QtQuick/Controls/Fusion/impl",
]
PLUGINS = ["platforms/qwindows.dll", "imageformats/qsvg.dll", "imageformats/qico.dll"]
# Shader compiler for the Direct3D renderer (also part of Windows 10/11; bundled for older setups).
EXTRA = ["d3dcompiler_47.dll"]

def imports(path):
    out = subprocess.run([OBJDUMP, "-p", path], capture_output=True, text=True, check=True).stdout
    return re.findall(r"DLL Name: (\S+)", out)

def main():
    qt, out, exes = sys.argv[1], sys.argv[2], sys.argv[3:]
    os.makedirs(out, exist_ok=True)
    search = [os.path.join(qt, "bin"), qt]
    todo = []
    for exe in exes:
        shutil.copy2(exe, out); todo.append(os.path.join(out, os.path.basename(exe)))
    for p in PLUGINS:
        dst = os.path.join(out, p); os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(os.path.join(qt, "plugins", p), dst); todo.append(dst)
    for m in QML_MODULES:
        src = os.path.join(qt, "qml", m)
        if not os.path.isdir(src):
            continue
        dst = os.path.join(out, "qml", m); os.makedirs(dst, exist_ok=True)
        for f in os.listdir(src):
            fp = os.path.join(src, f)
            if os.path.isfile(fp):  # files only: sub-modules (e.g. other styles) are left out
                shutil.copy2(fp, dst)
                if f.endswith(".dll"): todo.append(os.path.join(dst, f))
    for e in EXTRA:
        shutil.copy2(os.path.join(qt, e), out)
    # Follow DLL imports (Qt modules + MinGW runtime) until nothing new is needed.
    have = set()
    while todo:
        for dll in imports(todo.pop()):
            key = dll.lower()
            if key in have:
                continue
            for d in search:
                cand = os.path.join(d, dll)
                if os.path.isfile(cand):
                    have.add(key); shutil.copy2(cand, out); todo.append(os.path.join(out, dll)); break
            else:
                have.add(key)  # a Windows system DLL
    with open(os.path.join(out, "qt.conf"), "w") as f:
        f.write("[Paths]\nPrefix = .\nPlugins = .\nQmlImports = qml\n")
    print("deployed", len(exes), "apps to", out)

if __name__ == "__main__":
    main()
