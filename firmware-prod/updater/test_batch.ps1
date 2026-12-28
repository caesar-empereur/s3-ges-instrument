# Offline only. Use the actual batch scheduler with synthetic device identities.
$ErrorActionPreference='Stop'
$text=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'batch.ps1'))
. ([scriptblock]::Create($text.Substring(0,$text.IndexOf('$worker={'))))
$rows=@(1..20 | ForEach-Object { [pscustomobject]@{Port="COM$_";Serial=('{0:X12}' -f $_)} })
$targets=@(Select-Batch $rows 'UPDATE ALL')
if($targets.Count -ne 20) { throw 'Count' }
$subset=@(Select-Batch $rows 'UPDATE 1,COM14')
if($subset.Count -ne 2 -or $subset[1].Port -ne 'COM14') { throw 'Selection' }
foreach($choice in 'UPDATE 1,COM1','UPDATE 21','UPDATE 1,','UPDATE','ALL','') {
    $rejected=$false
    try { $null=Select-Batch $rows $choice } catch { $rejected=$true }
    if(!$rejected) { throw "Accepted: $choice" }
}
$rejected=$false
try { $null=Select-Batch ($rows+$rows) 'UPDATE ALL' } catch { $rejected=$true }
if(!$rejected) { throw 'Duplicate identity' }
Add-Type -TypeDefinition @'
using System;
using System.Threading;
public class BatchProbe {
    public static int count,active,peak;
    public static void Run() {
        lock(typeof(BatchProbe)) {
            count++;
            peak=Math.Max(peak,++active);
        }
        Thread.Sleep(150);
        Interlocked.Decrement(ref active);
    }
}
'@
$mock={
    param($target,$image,$build)
    [BatchProbe]::Run()
    if($image.Length -ne 64 -or $image[3] -ne 17) { throw 'Image mismatch' }
    if($target.Port -eq 'COM4' -and $build -eq 'failure') { throw 'Simulated failure' }
    'Verified'
}
$image=New-Object byte[] 64
$image[3]=17
Invoke-Batch $targets $mock $image 'success'
if([BatchProbe]::count -ne 20 -or [BatchProbe]::peak -lt 2 -or [BatchProbe]::peak -gt 10) { throw 'Concurrency' }
$failed=$false
try { Invoke-Batch $targets $mock $image 'failure' } catch { $failed=$_.Exception.Message -like 'Check failed*' }
if(!$failed -or [BatchProbe]::count -ne 40) { throw 'Fault isolation' }
Write-Host "PASS: 20 targets, peak $([BatchProbe]::peak), isolated failure"

# Exercise the generated worker with a fake transport. No serial ports available.
$bat=[IO.File]::ReadAllText((Join-Path $PSScriptRoot '../customer/updater/update-batch.bat'))
$body=$bat.Substring($bat.IndexOf('$worker={'))
$body=$body.Substring(0,$body.LastIndexOf('while($true)'))
$body=$body.Replace('New-Object IO.Ports.SerialPort','[MockPort]::new').Replace('[S3Rom]', '[MockRom]')
$body=$body.Substring(0,$body.IndexOf('function Get-Instruments')) +
    'function Get-Instruments { $target }' + [Environment]::NewLine +
    $body.Substring($body.IndexOf('$written=$false'))
if($body.Contains('SerialPort') -or !$body.Contains('[MockPort]::new')) { throw 'Unexpected transport' }
Add-Type -TypeDefinition @'
public class MockPort {
    public MockPort(string name,int baud) {}
    public void Open() {}
    public void Dispose() {}
}
public class MockRom {
    public string Label;
    public MockRom(MockPort port) {}
    public void Connect() {}
    public void WriteImage(byte[] bytes) { if(Label==null) throw new System.Exception(); }
    public void Restart() {}
    public void Confirm(string build) {}
}
'@
. ([scriptblock]::Create($body))
Invoke-Batch $subset $worker $image 'generated'
