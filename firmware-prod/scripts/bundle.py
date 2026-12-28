"""Publish the Windows customer tool. No private files or runtime shipped."""
from pathlib import Path
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "updater"
BAT = "更新固件.bat"


def monitor_script(source):
    # Share device selection and log rendering, never ship write code in monitor.
    header, rest = source.split("Add-Type -TypeDefinition", 1)
    shared = rest.split("# BEGIN SHARED CONSOLE\n", 1)[1].split("# END SHARED CONSOLE", 1)[0]
    header = header.split('set "S3_FILE=', 1)[0] + 'set "S3_MODE=monitor"\n' + header[header.index("echo S3 DRIVE"):]
    return header + shared + """
Write-Host '仪表运行监视，请关闭其他占用串口的软件。'
$target=Select-Instrument -Auto
if(!$target) { return }
if(@(Get-Instruments | Where-Object { $_.Port -eq $target.Port -and $_.Serial -eq $target.Serial }).Count -ne 1) { throw '设备已变化，请重新打开监视器。' }
$link=New-Object IO.Ports.SerialPort($target.Port,115200)
try {
    $link.DtrEnable=$false
    $link.RtsEnable=$false
    $link.Open()
    Show-InstrumentLog $link
} finally { $link.Dispose() }
"""


def export_script(source):
    # Ship one standalone BAT. Only reuse the launcher and USB identification.
    header = source.split('set "S3_FILE=', 1)[0]
    launcher = source[source.index("echo S3 DRIVE"):source.index("Add-Type -TypeDefinition")]
    launcher = launcher.replace('if not "%RESULT%"=="0" if not "%S3_MODE%"=="check" pause', 'pause')
    selection = source.split("# BEGIN SHARED CONSOLE\n", 1)[1].split("function Show-InstrumentLog", 1)[0]
    return header + launcher + selection + (SRC / "export.ps1").read_text(encoding="utf-8")


def bundle(image):
    folder = image.parent / "USB-updater"
    folder.mkdir(exist_ok=True)
    source = (SRC / BAT).read_text(encoding="utf-8")
    files = {
        BAT: source.replace("\n", "\r\n").encode(),
        "monitor.bat": monitor_script(source).replace("\n", "\r\n").encode(),
        "导出故障日志.bat": export_script(source).replace("\n", "\r\n").encode(),
        "README.md": (SRC / "README.md").read_bytes(),
    }
    for name, data in files.items():
        tmp = folder / (name + ".tmp")
        tmp.write_bytes(data)
        tmp.replace(folder / name)
    subprocess.run([str(folder / BAT), "--check", str(image)], check=True, timeout=60)
    path = image.parent / "USB-updater.zip"
    tmp = path.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items():
            z.writestr(name, data)
    tmp.replace(path)
    # Support can send this by itself, without the updater or an image.
    path = image.parent / "故障日志导出工具.zip"
    tmp = path.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("导出故障日志.bat", files["导出故障日志.bat"])
    tmp.replace(path)


if __name__ == "__main__":
    bundle(ROOT / "customer/instrument.bin")
