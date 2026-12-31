"""Publish the Windows customer tool. No private files or runtime shipped."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "updater"
BAT = "update-firmware.bat"


def monitor_script(source):
    # Share device selection and log rendering, never ship write code in monitor.
    header, rest = source.split("Add-Type -TypeDefinition", 1)
    shared = rest.split("# BEGIN SHARED CONSOLE\n", 1)[1].split("# END SHARED CONSOLE", 1)[0]
    header = header.split('set "S3_FILE=', 1)[0] + 'set "S3_MODE=monitor"\n' + header[header.index("echo S3 DRIVE"):]
    return header + shared + """
Write-Host 'Serial monitor. Close other programs that use this port.'
$target=Select-Instrument -Auto
if(!$target) { return }
if(@(Get-Instruments | Where-Object { $_.Port -eq $target.Port -and $_.Serial -eq $target.Serial }).Count -ne 1) { throw 'Device changed. Reopen monitor.bat.' }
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
    launcher = launcher.replace('if not "%RESULT%"=="0" if not "%S3_MODE%"=="check" call :wait', 'call :wait')
    selection = source.split("# BEGIN SHARED CONSOLE\n", 1)[1].split("function Show-InstrumentLog", 1)[0]
    return header + launcher + selection + (SRC / "export.ps1").read_text(encoding="utf-8")


def batch_script(source):
    header, rest = source.split("# BEGIN SELECTION", 1)
    update = rest.split("# BEGIN DEVICE UPDATE", 1)[1]
    lookup = header[header.index("function Get-Instruments"):header.index("function Select-Instrument")]
    header = header[:header.index("function Select-Instrument")] + header[header.index("# END SHARED CONSOLE"):]
    header = header.replace('if not "%RESULT%"=="0" if not', 'if not')
    template = (SRC / "batch.ps1").read_text(encoding="ascii")
    return header + template.replace("# INSERT DEVICE LOOKUP", lookup).replace("# INSERT DEVICE UPDATE", update)


def bundle(image):
    folder = image.parent
    source = (SRC / BAT).read_text(encoding="utf-8")
    files = {
        BAT: source.replace("\n", "\r\n").encode(),
        "update-batch.bat": batch_script(source).replace("\n", "\r\n").encode(),
        "monitor.bat": monitor_script(source).replace("\n", "\r\n").encode(),
        "export-fault-log.bat": export_script(source).replace("\n", "\r\n").encode(),
        "README.md": (SRC / "README.md").read_bytes(),
    }
    for name, data in files.items():
        if not name.isascii() or not data.isascii():
            raise ValueError(f"Customer tools must use ASCII text: {name}")
        tmp = folder / (name + ".tmp")
        tmp.write_bytes(data)
        tmp.replace(folder / name)
    # Test the same default lookup customers use when double-clicking.
    for name in (BAT, "update-batch.bat"):
        subprocess.run([str(folder / name), "--check"], check=True, timeout=60)


if __name__ == "__main__":
    import sys
    sys.path.insert(0, str(SRC))
    from firmware import ENC_NAME
    bundle(ROOT / "customer/updater" / ENC_NAME)
