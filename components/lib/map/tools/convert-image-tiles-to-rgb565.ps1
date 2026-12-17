param(
    [string]$Source = "D:\map\qgis\raster-png",
    [string]$Out = "D:\map\rgb565",
    [string[]]$Extensions = @(".png", ".jpg", ".jpeg"),
    [ValidateSet("Little", "Big")]
    [string]$Endian = "Little",
    [string]$Background = "White",
    [switch]$Force,
    [int]$Limit = 0
)

$ErrorActionPreference = "Stop"

if (!(Test-Path -LiteralPath $Source)) {
    throw "Source path not found: $Source"
}

Add-Type -AssemblyName System.Drawing

if (-not ("TileImageRgb565Converter" -as [type])) {
    Add-Type -ReferencedAssemblies "System.Drawing" -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

public static class TileImageRgb565Converter
{
    public static void ConvertFile(string inputPath, string outputPath, bool bigEndian, string backgroundName)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(outputPath));

        using (Image source = Image.FromFile(inputPath))
        using (Bitmap bitmap = new Bitmap(256, 256, PixelFormat.Format32bppArgb))
        {
            using (Graphics graphics = Graphics.FromImage(bitmap))
            {
                graphics.CompositingMode = System.Drawing.Drawing2D.CompositingMode.SourceOver;
                graphics.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.NearestNeighbor;
                graphics.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.Half;
                graphics.Clear(Color.FromName(backgroundName));
                graphics.DrawImage(source, 0, 0, 256, 256);
            }

            Rectangle rect = new Rectangle(0, 0, 256, 256);
            BitmapData data = bitmap.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            try
            {
                int stride = Math.Abs(data.Stride);
                byte[] argb = new byte[stride * 256];
                Marshal.Copy(data.Scan0, argb, 0, argb.Length);

                byte[] rgb565 = new byte[256 * 256 * 2];
                int outIndex = 0;
                for (int y = 0; y < 256; y++)
                {
                    int row = y * stride;
                    for (int x = 0; x < 256; x++)
                    {
                        int i = row + x * 4;
                        int b = argb[i + 0];
                        int g = argb[i + 1];
                        int r = argb[i + 2];
                        ushort value = (ushort)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));

                        if (bigEndian)
                        {
                            rgb565[outIndex++] = (byte)(value >> 8);
                            rgb565[outIndex++] = (byte)(value & 0xFF);
                        }
                        else
                        {
                            rgb565[outIndex++] = (byte)(value & 0xFF);
                            rgb565[outIndex++] = (byte)(value >> 8);
                        }
                    }
                }

                File.WriteAllBytes(outputPath, rgb565);
            }
            finally
            {
                bitmap.UnlockBits(data);
            }
        }
    }
}
'@
}

$sourceRoot = (Resolve-Path -LiteralPath $Source).Path.TrimEnd('\', '/')
$outRoot = $Out.TrimEnd('\', '/')
$normalizedExtensions = @($Extensions | ForEach-Object {
    if ($_.StartsWith(".")) { $_.ToLowerInvariant() } else { ".$($_.ToLowerInvariant())" }
})

$files = @(Get-ChildItem -LiteralPath $sourceRoot -Recurse -File |
    Where-Object { $normalizedExtensions -contains $_.Extension.ToLowerInvariant() } |
    Sort-Object FullName)

if ($Limit -gt 0 -and $files.Count -gt $Limit) {
    $files = @($files | Select-Object -First $Limit)
}

$expectedBytes = [int64]$files.Count * 256 * 256 * 2
Write-Host ("Source: {0}" -f $sourceRoot)
Write-Host ("Output: {0}" -f $outRoot)
Write-Host ("Extensions: {0}" -f ($normalizedExtensions -join ", "))
Write-Host ("Tiles: {0}, expected RGB565 size: {1:N2} GB" -f $files.Count, ($expectedBytes / 1GB))
Write-Host ("Endian: {0}" -f $Endian)
Write-Host ("Background: {0}" -f $Background)

$stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
$converted = 0
$skipped = 0
$failed = 0
$bigEndian = $Endian -eq "Big"

foreach ($file in $files) {
    $relative = $file.FullName.Substring($sourceRoot.Length).TrimStart('\', '/')
    $relativeBin = [System.IO.Path]::ChangeExtension($relative, ".bin")
    $dest = Join-Path $outRoot $relativeBin

    if (!$Force -and (Test-Path -LiteralPath $dest)) {
        $length = (Get-Item -LiteralPath $dest).Length
        if ($length -eq 131072) {
            $skipped++
            continue
        }
    }

    try {
        [TileImageRgb565Converter]::ConvertFile($file.FullName, $dest, $bigEndian, $Background)
        $converted++
    }
    catch {
        $failed++
        Write-Warning ("Failed: {0} - {1}" -f $file.FullName, $_.Exception.Message)
    }

    $done = $converted + $skipped + $failed
    if (($done % 100) -eq 0 -or $done -eq $files.Count) {
        $rate = if ($stopwatch.Elapsed.TotalSeconds -gt 0) { $done / $stopwatch.Elapsed.TotalSeconds } else { 0 }
        Write-Host ("{0}/{1} done, converted={2}, skipped={3}, failed={4}, {5:N1} tiles/s" -f `
            $done, $files.Count, $converted, $skipped, $failed, $rate)
    }
}

$stopwatch.Stop()
Write-Host ("Finished in {0:N1}s. converted={1}, skipped={2}, failed={3}" -f `
    $stopwatch.Elapsed.TotalSeconds, $converted, $skipped, $failed)

if ($failed -gt 0) {
    exit 1
}
