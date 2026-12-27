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
if not "%RESULT%"=="0" if not "%S3_MODE%"=="check" pause
exit /b %RESULT%
::POWERSHELL
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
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
    public S3Rom(SerialPort link) { port=link; }
    static void Require(bool ok,string message) {
        if (!ok) throw new InvalidDataException(message);
    }
    public static string Verify(byte[] image) {
        const string magic="S3GES-XTS-V2";
        Require(image.Length==Size && Encoding.ASCII.GetString(image,Meta,magic.Length)==magic,
                "请选择本仪表的 16 MiB 完整固件。");
        int check=Meta+magic.Length+16;
        using (var sha=SHA256.Create()) {
            sha.TransformBlock(image,0,check,null,0);
            sha.TransformFinalBlock(image,check+32,Size-check-32);
            for(int i=0;i<32;i++) Require(sha.Hash[i]==image[check+i],"固件校验失败，请重新获取原文件。");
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
    byte[] Response(byte op,int timeout) {
        var t=Stopwatch.StartNew();
        var frame=new List<byte>();
        bool inside=false,escape=false;
        while(t.ElapsedMilliseconds<timeout) {
            int b=port.ReadByte();
            if(b==0xc0) {
                if(inside && frame.Count>=8 && frame[0]==1 && frame[1]==op) {
                    int length=frame[2]+256*frame[3], data=op==0x14?20:0;
                    Require(!escape && frame.Count==length+8 && length>=data+2,
                            "设备应答长度错误，请核对机型。");
                    Require(frame[8+data]==0,"设备拒绝命令 "+op.ToString("X2")+"，错误码 "+frame[9+data]);
                    return frame.GetRange(8,data).ToArray();
                }
                inside=true; escape=false; frame.Clear();
            } else if(inside) {
                if(escape) {
                    Require(b==0xdc || b==0xdd,"串口应答损坏。");
                    b=b==0xdc?0xc0:0xdb; escape=false;
                } else if(b==0xdb) { escape=true; continue; }
                frame.Add((byte)b);
                Require(frame.Count<4096,"串口应答过长。");
            }
        }
        throw new TimeoutException("设备应答超时。");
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
            port.DiscardInBuffer();
            try { Send(8,sync); break; }
            catch(TimeoutException) { if(n==6) throw new TimeoutException("无法同步，请检查 USB 连接和下载模式。"); }
        }
        // Remaining SYNC replies are ignored by the opcode filter.
        CheckChip();
    }
    public void CheckChip() {
        byte[] info=Send(0x14,new byte[0]);
        Require(info.Length==20 && BitConverter.ToUInt32(info,12)==9 && (info[0]&5)==4
                && info[4]==7 && info[5]==4,"设备与此固件不兼容，已停止更新。请联系售后。");
        Send(0x0d,Words(0,0));
        Send(0x0b,Words(0,Size,65536,Sector,256,65535));
    }
    static bool Blank(byte[] image,int pos) {
        for(int i=pos;i<pos+Sector;i++) if(image[i]!=255) return false;
        return true;
    }
    int completed;
    string activeBuild;
    public int Address { get; private set; }
    public void Reconnect(SerialPort link) {
        port=link;
        Connect();
    }
    public void WriteImage(byte[] image) {
        string build=Verify(image);
        if(activeBuild==null) activeBuild=build;
        Require(activeBuild==build,"固件已变化，请重新开始。");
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
        Console.WriteLine("整片 16 MiB，实际传输 {0:F2} MiB，正在擦除空白区…",total/1048576.0);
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
                    Console.Write("\r写入进度 {0:F1}%  ",sent*100.0/total);
                }
                completed=index;
            }
        }
        Console.WriteLine();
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
                Require(build.StartsWith(match.Groups[1].Value),"启动版本与目标不符。");
                Require(match.Groups[2].Value=="ASSETS","资源加载失败。");
                return;
            }
            if(log.Length>8192) log=log.Substring(log.Length-8192);
        }
        throw new TimeoutException("未收到启动确认，请检查仪表屏幕与 USB 连接。");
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
        if(!$rows.Count) { Write-Host '未检测到仪表，请连接原生 USB 口。' }
        if($Auto -and $rows.Count -eq 1) { return $rows[0] }
        for($i=0;$i -lt $rows.Count;$i++) { Write-Host ($i+1) $rows[$i].Port 'USB' $rows[$i].Serial }
        $choice=([string](Read-Host '输入编号或 COM 端口，R 刷新，回车退出')).Trim()
        if(!$choice -or $choice -in 'Q','0') { return }
        if($choice -eq 'R') { continue }
        for($i=0;$i -lt $rows.Count;$i++) {
            if($choice -in ([string]($i+1)),$rows[$i].Port) { return $rows[$i] }
        }
        Write-Host '设备无效，请重新选择。'
    }
}
function Show-InstrumentLog($link) {
    Write-Host '【运行监视】' $link.PortName '按 Q 退出并释放串口。'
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
    } catch { Write-Host '运行监视已中断，请检查 USB 连接后重新打开 monitor.bat。' }
}
# END SHARED CONSOLE
$base=Split-Path -Parent $env:S3_SELF
$file=$env:S3_FILE
if(!$file) {
    $file=Join-Path $base 'instrument.bin'
    $other=Join-Path (Split-Path -Parent $base) 'instrument.bin'
    if(![IO.File]::Exists($file)) { $file=$other }
    elseif([IO.File]::Exists($other)) { Write-Host '发现两份固件，优先使用 BAT 同目录的文件。' }
}
if(![IO.File]::Exists($file)) { throw '找不到 instrument.bin，请把固件放在 BAT 旁或拖到 BAT 上。' }
Write-Host '固件文件' $file
if((Get-Item -LiteralPath $file).Length -ne 16777216) { throw '请选择 16 MiB 完整固件。' }
$image=[IO.File]::ReadAllBytes($file)
$build=[S3Rom]::Verify($image)
Write-Host '校验通过，构建号' $build
if($env:S3_MODE -eq 'check') { return }
Write-Host '请停稳车辆，关闭串口监视器。'
$target=Select-Instrument
if(!$target) { return }
Write-Host '目标' $target.Port $target.Serial '请核对仪表型号与端口。'
Write-Host '将更新程序、图片和语音，清空设置、配对及标定。写入期间请勿拔线或断电。'
if((Read-Host '输入 Y 并回车开始更新，其他输入取消') -ne 'Y') { Write-Host '已取消，未写入设备。'; return }
$written=$false
$timer=[Diagnostics.Stopwatch]::StartNew()
if(@(Get-Instruments | Where-Object { $_.Port -eq $target.Port -and $_.Serial -eq $target.Serial }).Count -ne 1) { throw '设备已变化，请重新选择。' }
$link=New-Object IO.Ports.SerialPort($target.Port,115200)
try {
    Write-Host '[1/3] 正在检查设备兼容性…'
    $link.Open()
    $rom=[S3Rom]::new($link)
    $rom.Connect()
    Write-Host '[2/3] 正在更新整片固件…'
    for($retry=0;;$retry++) {
        try {
            $rom.WriteImage($image)
            break
        } catch {
            $reason=$_.Exception.GetBaseException()
            Write-Host
            Write-Host ('写入中断，地址 0x{0:X8}，{1}' -f $rom.Address,$reason.Message)
            if($retry -ge 3 -or ($reason -isnot [IO.IOException] -and $reason -isnot [TimeoutException])) { throw }
            try { $link.Dispose() } catch {}
            Write-Host '正在重新连接原仪表，请保持供电和 USB 连接。'
            for($n=0;$n -lt 12;$n++) {
                Start-Sleep -Milliseconds 500
                $same=@(Get-Instruments | Where-Object Serial -eq $target.Serial)
                if($same.Count -eq 1) { break }
            }
            if($same.Count -ne 1) { throw '未找到原仪表，已停止。' }
            $link=New-Object IO.Ports.SerialPort($same[0].Port,115200)
            $link.Open()
            $rom.Reconnect($link)
        }
    }
    Write-Host '[3/3] 正在重启并确认版本和资源…'
    $written=$true
    $rom.Restart()
} catch {
    if($written) { Write-Host '写入已完成，自动重启失败。请断开 USB，彻底关机后正常开机。'; throw }
    Write-Host '未确认更新成功。若写入中断，屏幕可能暂时无显示。请彻底关机，按住 BOOT 接回 USB 并开机，松开 BOOT 后用同一固件重新运行。'
    throw
} finally { $link.Dispose() }
Write-Host '已写完。若 45 秒后仍黑屏，请拔掉 USB，用电源键彻底关机，等 5 秒后不按 BOOT 正常开机。'
Start-Sleep -Milliseconds 500
for($i=0;$i -lt 15;$i++) {
    $found=@(Get-Instruments | Where-Object Serial -eq $target.Serial)
    if($found.Count -eq 1) { break }
    Start-Sleep -Milliseconds 300
}
if($found.Count -ne 1) { throw '未找到原设备，请检查 USB 连接。' }
$link=New-Object IO.Ports.SerialPort($found[0].Port,115200)
try {
    $link.Open()
    [S3Rom]::new($link).Confirm($build)
    Write-Host ('【更新成功】已确认版本和资源，总耗时 {0:F1} 秒。' -f $timer.Elapsed.TotalSeconds)
    Show-InstrumentLog $link
} finally { $link.Dispose() }
