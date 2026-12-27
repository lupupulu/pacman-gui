"""将本次交叉编译的完整应用目录打包为 x64 MSI。"""
import subprocess
import sys
import uuid
import xml.etree.ElementTree as ET
from pathlib import Path

app = Path(sys.argv[1])
version = sys.argv[2]
upgrade = uuid.UUID("4dcbd0dc-41b0-4fb2-a539-df9b076e325a")
root = ET.Element("Wix", xmlns="http://schemas.microsoft.com/wix/2006/wi")
add = ET.SubElement
product = add(root, "Product", Id="*", Name="pacman-gui", Language="1033",
              Version=version, Manufacturer="lupupulu", UpgradeCode=str(upgrade).upper())
add(product, "Package", InstallerVersion="500", Compressed="yes", InstallScope="perMachine")
add(product, "MajorUpgrade", DowngradeErrorMessage="A newer version of pacman-gui is installed.")
add(product, "Media", Id="1", Cabinet="app.cab", EmbedCab="yes")
target = add(product, "Directory", Id="TARGETDIR", Name="SourceDir")
add(target, "Directory", Id="ProgramMenuFolder")
programs = add(target, "Directory", Id="ProgramFiles64Folder")
install = add(programs, "Directory", Id="INSTALLDIR", Name="pacman-gui")
feature = add(product, "Feature", Id="Main", Title="pacman-gui", Level="1")

# 每个文件单独作为组件，按安装相对路径保持跨版本 GUID 稳定。
dirs = {app: install}
for path in sorted(app.rglob("*")):
    parent = dirs[path.parent]
    guid = uuid.uuid5(upgrade, path.relative_to(app).as_posix())
    if path.is_dir():
        dirs[path] = add(parent, "Directory", Id="D" + guid.hex, Name=path.name)
        continue
    cid = "C" + guid.hex
    component = add(parent, "Component", Id=cid, Guid=str(guid).upper(), Win64="yes")
    file = add(component, "File", Id="F" + guid.hex, Name=path.name,
               Source=path.relative_to(app).as_posix(),
               KeyPath="yes")
    if path == app / "pacman-gui.exe":
        add(file, "Shortcut", Id="StartMenu", Directory="ProgramMenuFolder",
            Name="pacman-gui", WorkingDirectory="INSTALLDIR", Advertise="yes")
    add(feature, "ComponentRef", Id=cid)

source = app / "installer.wxs"
ET.ElementTree(root).write(source, encoding="utf-8", xml_declaration=True)
output = app.parent / f"pacman-gui-{version}-x64.msi"
subprocess.run(["wixl", "-a", "x64", "-o", str(output), str(source)], check=True)
print(output)
