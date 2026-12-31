@echo off
setlocal DisableDelayedExpansion
chcp 65001 >nul
set "S3_SELF=%~f0"
set "S3_FILE=%~1"
set "S3_MODE=update"
if /i "%~1"=="--check" set "S3_MODE=check"
if /i "%~1"=="--check" set "S3_FILE=%~2"
echo S3 DRIVE - USB
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -Command "$ErrorActionPreference='Stop'; try { $s=[IO.File]::ReadAllText($env:S3_SELF); & ([scriptblock]::Create(($s -split '(?m)^::POWERSHELL\r?$',2)[1])) } catch { Write-Host ('[ERROR] '+$_.Exception.GetBaseException().Message); exit 1 }"
set "RESULT=%errorlevel%"
if not "%RESULT%"=="0" if not "%S3_MODE%"=="check" call :wait
exit /b %RESULT%
:wait
echo Press any key to exit...
pause >nul
exit /b %RESULT%
::POWERSHELL
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
[Threading.Thread]::CurrentThread.CurrentUICulture = [Globalization.CultureInfo]::GetCultureInfo('en-US')
[Threading.Thread]::CurrentThread.CurrentCulture = [Globalization.CultureInfo]::InvariantCulture
$ProgressPreference='SilentlyContinue'
Add-Type -TypeDefinition @'
using System;
using System.Diagnostics;
using System.IO;
using System.IO.Ports;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Collections.Generic;

public class S3Rom {
    const int Size=16<<20, Sector=4096, Block=1024, Meta=0x17000;
    SerialPort port;
    public string Label;
    public S3Rom(SerialPort link) { port=link; }
    static void Require(bool ok,string message) {
        if (!ok) throw new InvalidDataException(message);
    }
    public static string Verify(byte[] image) {
        const string magic="S3GES-XTS-V2";
        Require(image.Length==Size && Encoding.ASCII.GetString(image,Meta,magic.Length)==magic,
                "Select the full 16 MiB firmware image for this instrument.");
        int check=Meta+magic.Length+16;
        using (var sha=SHA256.Create()) {
            sha.TransformBlock(image,0,check,null,0);
            sha.TransformFinalBlock(image,check+32,Size-check-32);
            for(int i=0;i<32;i++) Require(sha.Hash[i]==image[check+i],"Firmware checksum failed. Download a fresh copy.");
        }
        return BitConverter.ToString(image,check-16,16).Replace("-","").ToLowerInvariant();
    }
    static byte[] Words(params int[] values) {
        byte[] b=new byte[values.Length*4];
        Buffer.BlockCopy(values,0,b,0,b.Length);
        return b;
    }
    // ESP32-S3 ROM serial protocol, with SLIP framing.
    public static byte[] Packet(byte op,byte[] payload,byte checksum) {
        byte[] raw=new byte[8+payload.Length];
        raw[1]=op; raw[2]=(byte)payload.Length; raw[3]=(byte)(payload.Length>>8);
        raw[4]=checksum;
        payload.CopyTo(raw,8);
        var encoded=new List<byte>(raw.Length+32){0xc0};
        foreach(byte b in raw) {
            if(b==0xc0 || b==0xdb) {
                encoded.Add(0xdb); encoded.Add(b==0xc0?(byte)0xdc:(byte)0xdd);
            } else encoded.Add(b);
        }
        encoded.Add(0xc0);
        return encoded.ToArray();
    }
    // A read may contain part of a frame or several SYNC replies.
    readonly byte[] rx=new byte[512];
    int cursor,available;
    protected virtual int ReadChunk(byte[] buffer) {
        return port.Read(buffer,0,buffer.Length);
    }
    protected byte[] Response(byte op,int timeout) {
        var t=Stopwatch.StartNew();
        var frame=new List<byte>();
        bool inside=false,escape=false;
        while(t.ElapsedMilliseconds<timeout) {
            if(cursor==available) {
                cursor=available=0;
                int count=ReadChunk(rx);
                if(count<=0) throw new IOException("USB port closed during a response.");
                available=count;
            }
            int b=rx[cursor++];
            if(b==0xc0) {
                if(inside && frame.Count>=8 && frame[0]==1 && frame[1]==op) {
                    int length=frame[2]+256*frame[3], data=op==0x14?20:0;
                    Require(!escape && frame.Count==length+8 && length>=data+2,
                            "Unexpected response length. Check the instrument model.");
                    Require(frame[8+data]==0,"Device rejected command 0x"+op.ToString("X2")+", error code "+frame[9+data]);
                    return frame.GetRange(8,data).ToArray();
                }
                inside=true; escape=false; frame.Clear();
            } else if(inside) {
                if(escape) {
                    Require(b==0xdc || b==0xdd,"Corrupt serial response.");
                    b=b==0xdc?0xc0:0xdb; escape=false;
                } else if(b==0xdb) { escape=true; continue; }
                frame.Add((byte)b);
                Require(frame.Count<4096,"Serial response too long.");
            }
        }
        throw new TimeoutException("Device response timed out.");
    }
    protected virtual byte[] Send(byte op,byte[] data,byte checksum=0) {
        byte[] packet=Packet(op,data,checksum);
        int timeout=op==8?500:op==2?120000:20000;
        if(port.ReadTimeout!=timeout) port.ReadTimeout=timeout;
        port.Write(packet,0,packet.Length);
        return Response(op,timeout);
    }
    public void Connect() {
        port.WriteTimeout=5000;
        byte[] sync=new byte[36];
        sync[0]=7; sync[1]=7; sync[2]=18; sync[3]=32;
        for(int i=4;i<36;i++) sync[i]=0x55;
        for(int n=0;n<7;n++) {
            // Preserve a manual BOOT + RESET session. Reset only if initial SYNC times out.
            if(n==1) {
                port.RtsEnable=false; port.DtrEnable=false; Thread.Sleep(100);
                port.DtrEnable=true; port.RtsEnable=false; Thread.Sleep(100);
                port.RtsEnable=true; port.DtrEnable=false; port.RtsEnable=true; Thread.Sleep(100);
                port.DtrEnable=false; port.RtsEnable=false; Thread.Sleep(150);
            }
            cursor=available=0;
            port.DiscardInBuffer();
            try { Send(8,sync); break; }
            catch(TimeoutException) { if(n==6) throw new TimeoutException("Sync failed. Check the USB cable and download mode."); }
        }
        // Remaining SYNC replies are ignored by the opcode filter.
        CheckChip();
    }
    public void CheckChip() {
        byte[] info=Send(0x14,new byte[0]);
        Require(info.Length==20 && BitConverter.ToUInt32(info,12)==9 && (info[0]&5)==4
                && info[4]==7 && info[5]==4,"Incompatible device. Update stopped. Contact support.");
        Send(0x0d,Words(0,0));
        Send(0x0b,Words(0,Size,65536,Sector,256,65535));
    }
    static bool Blank(byte[] image,int pos) {
        for(int i=pos;i<pos+Sector;i++) if(image[i]!=255) return false;
        return true;
    }
    int completed;
    public int CompletedGroups { get { return completed; } }
    string activeBuild;
    public int Address { get; private set; }
    public void Reconnect(SerialPort link) {
        port=link;
        Connect();
    }
    public void WriteImage(byte[] image) {
        string build=Verify(image);
        if(activeBuild==null) activeBuild=build;
        Require(activeBuild==build,"Firmware changed. Restart the updater.");
        int index=0;
        var runs=new List<int[]>();
        int total=0,sent=0;
        for(int start=0,end;start<Size;start=end) {
            bool blank=Blank(image,start);
            end=start+Sector;
            while(end<Size && Blank(image,end)==blank) end+=Sector;
            runs.Add(new int[]{start,end,blank?0:start==0?2:1});
            if(!blank) total+=end-start;
        }
        if(completed==0) Console.WriteLine("{0}Full image: 16 MiB. Transfer: {1:F2} MiB. Erasing blank areas...",
            Label==null ? "" : "["+Label+"] ",total/1048576.0);
        // Erase blank runs without sending FF, then write data and finally bootloader.
        for(int pass=0;pass<3;pass++) foreach(int[] run in runs) {
            if(run[2]!=pass) continue;
            // Each group has its own erase and sequence. Retry only whole groups.
            int stride=pass==0 ? 1048576 : 65536;
            for(int start=run[0];start<run[1];start+=stride) {
                int size=Math.Min(stride,run[1]-start);
                if(index++<completed) {
                    if(pass!=0) sent+=size;
                    continue;
                }
                Address=start;
                Send(2,Words(size,size/Block,Block,start,0));
                if(pass!=0) {
                    for(int pos=start;pos<start+size;pos+=Block) {
                        Address=pos;
                        byte[] data=new byte[Block+16];
                        Words(Block,(pos-start)/Block,0,0).CopyTo(data,0);
                        Buffer.BlockCopy(image,pos,data,16,Block);
                        byte checksum=0xef;
                        for(int i=16;i<data.Length;i++) checksum^=data[i];
                        Send(3,data,checksum);
                    }
                    sent+=size;
                    if(Label==null) Console.Write("\rWriting: {0,5:F1}%  ",sent*100.0/total);
                    else if(sent==total || sent*10/total!=(sent-size)*10/total)
                        Console.WriteLine("[{0}] Writing: {1:F1}%",Label,sent*100.0/total);
                }
                completed=index;
            }
        }
        if(Label==null) Console.WriteLine();
    }
    public void Restart() {
        port.DtrEnable=false; port.RtsEnable=true; Thread.Sleep(200);
        port.RtsEnable=false; Thread.Sleep(200);
    }
    public void Confirm(string build) {
        string log="";
        var timer=Stopwatch.StartNew();
        while(timer.Elapsed.TotalSeconds<45) {
            Thread.Sleep(100);
            log+=port.ReadExisting();
            var match=Regex.Match(log,@"S3GES_READY ([a-f0-9]{8,32}) (ASSETS|ERROR)");
            if(match.Success) {
                Require(build.StartsWith(match.Groups[1].Value),"The running build does not match the selected firmware.");
                Require(match.Groups[2].Value=="ASSETS","Failed to load assets.");
                return;
            }
            if(log.Length>8192) log=log.Substring(log.Length-8192);
        }
        throw new TimeoutException("Startup not confirmed. Check the display and USB connection.");
    }
}
'@

# BEGIN SHARED CONSOLE
function Get-Instruments {
    foreach($dev in Get-CimInstance Win32_SerialPort) {
        if($dev.PNPDeviceID -notlike 'USB\VID_303A&PID_1001*') { continue }
        $parent=(Get-PnpDeviceProperty -InstanceId $dev.PNPDeviceID -KeyName DEVPKEY_Device_Parent -ErrorAction SilentlyContinue).Data
        if($parent -notlike 'USB\VID_303A&PID_1001\*') { continue }
        $uid=($parent.Split('\')[-1] -replace ':','').ToUpperInvariant()
        if($uid -match '^[0-9A-F]{12}$') {
            [pscustomobject]@{Port=$dev.DeviceID; Serial=$uid}
        }
    }
}
function Select-Instrument([switch]$Auto) {
    while($true) {
        $rows=@(Get-Instruments)
        if(!$rows.Count) { Write-Host 'No instrument found. Connect to the native USB port.' }
        if($Auto -and $rows.Count -eq 1) { return $rows[0] }
        for($i=0;$i -lt $rows.Count;$i++) { Write-Host ($i+1) $rows[$i].Port 'USB' $rows[$i].Serial }
        $choice=([string](Read-Host 'Enter a number or COM port, R to refresh, or Enter to exit')).Trim()
        if(!$choice -or $choice -in 'Q','0') { return }
        if($choice -eq 'R') { continue }
        for($i=0;$i -lt $rows.Count;$i++) {
            if($choice -in ([string]($i+1)),$rows[$i].Port) { return $rows[$i] }
        }
        Write-Host 'Invalid selection. Try again.'
    }
}
function Show-InstrumentLog($link) {
    Write-Host '[Monitor]' $link.PortName 'Press Q to exit and release the port.'
    $link.Encoding=[Text.Encoding]::UTF8
    $pending=''
    try {
        while($link.IsOpen) {
            if(![Console]::IsInputRedirected -and [Console]::KeyAvailable -and [Console]::ReadKey($true).Key -eq 'Q') { return }
            $pending+=$link.ReadExisting()
            while(($n=$pending.IndexOf("`n")) -ge 0) {
                $line=$pending.Substring(0,$n).TrimEnd() -replace '\x1b\[[0-9;]*m',''
                $pending=$pending.Substring($n+1)
                # Display application status only. Skip ROM and system messages.
                if($line -match '^[IEWDV] \(\d+\) (QMI|fps|GPS|battery|power|dashboard|OBD|panel|assets|voice|boot_ui|touch|horizon|lvgl_display|update): ') {
                    Write-Host $line
                }
            }
            if($pending.Length -gt 8192) { $pending='' }
            Start-Sleep -Milliseconds 80
        }
    } catch { Write-Host 'Monitor disconnected. Check USB and reopen monitor.bat.' }
}
# END SHARED CONSOLE
$base=Split-Path -Parent $env:S3_SELF
$file=$env:S3_FILE
if(!$file) {
    $file=Join-Path $base 'esp32s3-21-amoled-ges-enc.bin'
}
if(![IO.File]::Exists($file)) { throw 'Missing esp32s3-21-amoled-ges-enc.bin. Place it next to the script or drop it onto the script.' }
Write-Host 'Firmware:' $file
if((Get-Item -LiteralPath $file).Length -ne 16777216) { throw 'Select a full 16 MiB firmware image.' }
$image=[IO.File]::ReadAllBytes($file)
$build=[S3Rom]::Verify($image)
Write-Host 'Checksum OK. Build:' $build
if($env:S3_MODE -eq 'check') { return }
# BEGIN SELECTION
Write-Host 'Park the vehicle and close all serial monitors before updating.'
$target=Select-Instrument
if(!$target) { return }
Write-Host 'Target:' $target.Port $target.Serial 'Check the instrument model and port.'
Write-Host 'This replaces the firmware, images and audio.'
Write-Host 'WARNING: This erases settings, pairings, calibration, fault logs and unsaved trips.'
Write-Host 'Keep power and USB connected. Do not let the PC sleep.'
if((Read-Host 'Type Y and press Enter to update. Any other input cancels') -ne 'Y') { Write-Host 'Canceled. Nothing was written.'; return }
# BEGIN DEVICE UPDATE
$written=$false
$timer=[Diagnostics.Stopwatch]::StartNew()
$current=@(Get-Instruments | Where-Object { $_.Port -eq $target.Port -or $_.Serial -eq $target.Serial })
if($current.Count -ne 1 -or $current[0].Port -ne $target.Port -or $current[0].Serial -ne $target.Serial) { throw 'Device changed. Select the instrument again.' }
$link=New-Object IO.Ports.SerialPort($target.Port,115200)
try {
    Write-Host '[1/3] Checking device compatibility...'
    $link.Open()
    $rom=[S3Rom]::new($link)
    if($batchMode) { $rom.Label=$target.Port }
    $rom.Connect()
    Write-Host '[2/3] Updating firmware...'
    $stalled=0
    $checkpoint=0
    $maxRetries=20
    for($retry=0;;$retry++) {
        try {
            $rom.WriteImage($image)
            break
        } catch {
            $reason=$_.Exception.GetBaseException()
            [Console]::WriteLine()
            Write-Host ('Write interrupted at 0x{0:X8} after {1:F1} s.' -f $rom.Address,$timer.Elapsed.TotalSeconds)
            Write-Host $reason.Message
            if($reason -isnot [IO.IOException] -and $reason -isnot [TimeoutException]) { throw }
            # Count only fully acknowledged groups, never a partial packet.
            if($rom.CompletedGroups -gt $checkpoint) {
                $checkpoint=$rom.CompletedGroups
                $stalled=0
            }
            if($retry -ge $maxRetries -or $stalled -ge 3) {
                Write-Host 'Retry limit reached. Check the USB cable, port and power before recovery.'
                throw
            }
            $stalled++
            try { $link.Dispose() } catch {}
            Write-Host ('Reconnecting ({0}/{1}). Keep power and USB connected.' -f ($retry+1),$maxRetries)
            for($n=0;$n -lt 12;$n++) {
                Start-Sleep -Milliseconds 500
                $same=@(Get-Instruments | Where-Object Serial -eq $target.Serial)
                if($same.Count -eq 1) { break }
            }
            if($same.Count -ne 1) { throw 'Original instrument not found. Update stopped.' }
            $link=New-Object IO.Ports.SerialPort($same[0].Port,115200)
            $link.Open()
            $rom.Reconnect($link)
        }
    }
    Write-Host '[3/3] Restarting and verifying the build and assets...'
    $written=$true
    $rom.Restart()
} catch {
    if($written) { Write-Host 'Write complete. Restart failed. Disconnect USB, power off and restart normally.'; throw }
    Write-Host 'Update not confirmed. An interrupted write may leave the screen blank.'
    Write-Host 'For recovery, power off. Hold BOOT while reconnecting USB and powering on.'
    Write-Host 'Release BOOT and run the updater again with the same firmware.'
    throw
} finally { $link.Dispose() }
Write-Host 'Write complete. Keep USB connected until verification finishes.'
Start-Sleep -Milliseconds 500
for($i=0;$i -lt 15;$i++) {
    $found=@(Get-Instruments | Where-Object Serial -eq $target.Serial)
    if($found.Count -eq 1) { break }
    Start-Sleep -Milliseconds 300
}
if($found.Count -ne 1) { throw 'Original device not found. Check the USB connection.' }
$link=New-Object IO.Ports.SerialPort($found[0].Port,115200)
try {
    $link.Open()
    [S3Rom]::new($link).Confirm($build)
    Write-Host ('[Success] Build and assets verified in {0:F1} seconds.' -f $timer.Elapsed.TotalSeconds)
    if(!$batchMode) { Show-InstrumentLog $link }
} finally { $link.Dispose() }
