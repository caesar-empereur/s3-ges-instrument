Write-Host 'Fault log export. Close any other serial monitors first.'
$target=Select-Instrument -Auto
if(!$target) { return }
if(@(Get-Instruments | Where-Object { $_.Port -eq $target.Port -and $_.Serial -eq $target.Serial }).Count -ne 1) {
    throw 'Device changed. Reopen the export tool.'
}
$link=New-Object IO.Ports.SerialPort($target.Port,115200)
$link.DtrEnable=$false
$link.RtsEnable=$false
$link.ReadTimeout=300
$link.WriteTimeout=1500
$complete=$false
try {
    $link.Open()
    $link.DiscardInBuffer()
    $timer=[Diagnostics.Stopwatch]::StartNew()
    $next=0
    $header=$null
    while($timer.ElapsedMilliseconds -lt 20000) {
        if($timer.ElapsedMilliseconds -ge $next) {
            $link.Write("`nS3DIAG?`n")
            $next=$timer.ElapsedMilliseconds+2200
        }
        try { $line=$link.ReadLine().Trim() }
        catch [TimeoutException] { continue }
        if($line -cmatch '^S3DIAG BEGIN build=[0-9a-f]{8,16} reset=\d+ count=([0-4])$') {
            $header=$line
            $expected=[int]$Matches[1]
            $rows=@()
        } elseif($header -and $line -cmatch '^S3DIAG ROW S3GES/1 event=\d+ reason=[a-z_]+ build=[0-9a-f]{0,16} stage=[a-z_]+ last_ms=\d+ page=-?\d+ internal=\d+ largest=\d+ psram=\d+ core=-?\d+ pc=0x[0-9a-f]{8} bt=[0-9a-f]{8}(,[0-9a-f]{8}){5}$') {
            $rows+=$line
        } elseif($header -and $line -ceq 'S3DIAG END') {
            if($rows.Count -eq $expected) { $complete=$true; break }
            $header=$null
        }
    }
} finally { $link.Dispose() }
if(!$complete) { throw 'Incomplete report. Check that the instrument is running and supports fault export. Close other serial tools and retry.' }
$name='S3-faults-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+'.txt'
$report=@("Exported $(Get-Date -Format o)",$header)+$rows
if(!$expected) { $report+='No retained fault records.' }
$folder=Split-Path -Parent $env:S3_SELF
try {
    $path=Join-Path $folder $name
    [IO.File]::WriteAllLines($path,[string[]]$report)
} catch {
    $path=Join-Path ([Environment]::GetFolderPath('Desktop')) $name
    [IO.File]::WriteAllLines($path,[string[]]$report)
}
Write-Host "Exported $expected fault record(s). Send this TXT file to support."
Write-Host $path
