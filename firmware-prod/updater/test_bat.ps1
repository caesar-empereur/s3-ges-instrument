# Offline regression test. No serial port is opened.
$ErrorActionPreference = 'Stop'
$bat = Get-ChildItem -Path $PSScriptRoot -Filter '*.bat' -File
$text = [IO.File]::ReadAllText($bat.FullName)
$source = [regex]::Match($text, "(?s)Add-Type -TypeDefinition @'\r?\n(.*?)\r?\n'@").Groups[1].Value
if (!$source) { throw 'Missing BAT transport' }
$options=@{}
if ($PSVersionTable.PSEdition -eq 'Core') {
    $options.ReferencedAssemblies=@((Get-ChildItem "$PSHOME/ref/*.dll").FullName) + [IO.Ports.SerialPort].Assembly.Location
}
Add-Type @options -TypeDefinition ($source + @'

public class MockRom : S3Rom {
    public MockRom():base(null) {}
    byte[] flash=new byte[16<<20], info=new byte[20];
    int start,end,next,sent,commands;
    readonly int[] interruptions={0x61800,0xB5000,0x106400,0x15B400};
    int interruption,resent;
    static void Assert(bool ok) { if(!ok) throw new Exception("ROM test failed"); }
    readonly Queue<byte[]> chunks=new Queue<byte[]>();
    protected override int ReadChunk(byte[] buffer) {
        if(chunks.Count==0) return 0;
        byte[] part=chunks.Dequeue();
        part.CopyTo(buffer,0);
        return part.Length;
    }
    void TestResponses() {
        // Split an escape sequence, coalesce frames, then skip a stale SYNC.
        chunks.Enqueue(new byte[]{0xc0,1,3,2,0,0xdb});
        chunks.Enqueue(new byte[]{0xdc,0,0,0,0,0,0xc0,
            0xc0,1,8,2,0,0,0,0,0,0,0,0xc0,
            0xc0,1,2,2,0,0,0,0,0,0,0,0xc0});
        Response(3,1000);
        Response(2,1000);
        chunks.Enqueue(new byte[]{0xc0,1,3,2,0,0,0,0,0,1,2,0xc0});
        try { Response(3,1000); throw new Exception("Accepted rejected command"); }
        catch(InvalidDataException) {}
        chunks.Enqueue(new byte[]{0xc0,1,3});
        try { Response(3,1000); throw new Exception("Accepted truncated frame"); }
        catch(IOException) {}
    }
    protected override byte[] Send(byte op,byte[] b,byte checksum) {
        commands++;
        if(op==20) return info;
        if(op==13 || op==11) return null;
        if(op==2) {
            start=next=BitConverter.ToInt32(b,12);
            end=start+BitConverter.ToInt32(b,0);
            Assert(BitConverter.ToInt32(b,16)==0 && BitConverter.ToInt32(b,8)==1024);
            Assert((end-start)==BitConverter.ToInt32(b,4)*1024);
            for(int i=start;i<end;i++) flash[i]=255;
        } else {
            Assert(op==3 && b.Length==1040 && next+1024<=end);
            Assert((next-start)==BitConverter.ToInt32(b,4)*1024);
            for(int i=16;i<b.Length;i++) checksum^=b[i];
            Assert(checksum==239);
            Array.Copy(b,16,flash,next,1024);
            next+=1024; sent+=1024;
            if(interruption<interruptions.Length && next==interruptions[interruption]) {
                interruption++;
                resent+=next-start;
                throw new IOException("lost ACK");
            }
        }
        return null;
    }
    public void Test(byte[] image) {
        TestResponses();
        bool rejected=false;
        try { CheckChip(); } catch(InvalidDataException) { rejected=true; }
        Assert(rejected && commands==1);
        info[0]=4; info[4]=7; info[5]=4; info[12]=9;
        CheckChip();
        Assert(commands==4);
        image[20]^=1;
        rejected=false;
        try { WriteImage(image); } catch(InvalidDataException) { rejected=true; }
        Assert(rejected && commands==4);
        image[20]^=1;
        int checkpoint=0;
        foreach(int offset in interruptions) {
            try { WriteImage(image); throw new Exception("Missing interruption"); }
            catch(IOException) { Assert(Address==offset-1024); }
            Assert(CompletedGroups>checkpoint);
            checkpoint=CompletedGroups;
            CheckChip();
        }
        WriteImage(image);
        Assert(sent==ExpectedBytes(image)+resent);
        Assert(start==0 && sent>0 && sent<image.Length);
        for(int i=0;i<image.Length;i++) Assert(flash[i]==image[i]);
        Assert(BitConverter.ToString(Packet(3,new byte[]{192,219},239))==
            "C0-00-03-02-00-EF-00-00-00-DB-DC-DB-DD-C0");
        Console.WriteLine("PASS: {0} bytes including retry, full image matched",sent);
    }
    static int ExpectedBytes(byte[] image) {
        int size=0;
        for(int offset=0;offset<image.Length;offset+=4096)
            for(int i=offset;i<offset+4096;i++)
                if(image[i]!=255) { size+=4096; break; }
        return size;
    }
}
'@)
$bin = Join-Path $PSScriptRoot '../customer/updater/esp32s3-21-amoled-ges-enc.bin'
[MockRom]::new().Test([IO.File]::ReadAllBytes($bin))
