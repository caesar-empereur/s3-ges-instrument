function Select-Batch($rows, $choice) {
    if(!$rows.Count) { throw 'No instruments found.' }
    if(@($rows | Group-Object Serial | Where-Object Count -gt 1).Count -or
       @($rows | Group-Object Port | Where-Object Count -gt 1).Count) {
        throw 'Duplicate USB identity or port. Disconnect duplicate devices and refresh.'
    }
    if($choice -ceq 'UPDATE ALL') { return $rows }
    if(!$choice.StartsWith('UPDATE ')) { throw 'Use UPDATE ALL or UPDATE 1,3,COM48.' }
    $picked=@()
    foreach($token in $choice.Substring(7).Split(',')) {
        $name=$token.Trim()
        $row=$null
        for($i=0;$i -lt $rows.Count;$i++){
            if($name -in ([string]($i+1)),$rows[$i].Port) { $row=$rows[$i]; break }
        }
        if(!$row -or $row -in $picked) { throw "Invalid or repeated selection: $name" }
        $picked+=$row
    }
    return $picked
}

function Invoke-Batch($targets, $worker, $image, $build) {
    $pool=[RunspaceFactory]::CreateRunspacePool(1,10)
    $pending=@()
    $failed=0
    $log=Join-Path ([IO.Path]::GetTempPath()) ('S3-batch-'+[Guid]::NewGuid().ToString('N')+'.txt')
    $pool.Open()
    try {
        foreach($target in $targets) {
            $ps=[PowerShell]::Create()
            $ps.RunspacePool=$pool
            $null=$ps.AddScript($worker.ToString(),$true).AddArgument($target).AddArgument($image).AddArgument($build)
            $pending+=[pscustomobject]@{Target=$target; Shell=$ps; Task=$ps.BeginInvoke()}
        }
        while($pending.Count) {
            foreach($job in $pending) {
                if(!$job.Task.IsCompleted) { continue }
                $ps=$job.Shell
                $result='PASS'
                try {
                    $reply=$ps.EndInvoke($job.Task)
                    if($ps.HadErrors -or $reply.Count -ne 1 -or $reply[0] -ne 'Verified') {
                        throw "Verification incomplete. $($ps.Streams.Error)"
                    }
                } catch {
                    $failed++
                    $result='FAILED: '+$_.Exception.GetBaseException().Message
                }
                $line="$build $($job.Target.Port) $($job.Target.Serial) $result"
                Write-Host $line
                try { Add-Content -LiteralPath $log -Value $line -Encoding UTF8 -ErrorAction Stop }
                catch { Write-Host 'Could not save the result log.' }
                $ps.Dispose()
                $pending=@($pending | Where-Object { $_ -ne $job })
            }
            if($pending.Count) { Start-Sleep -Milliseconds 250 }
        }
    } finally {
        foreach($job in $pending) {
            try { $null=$job.Shell.EndInvoke($job.Task) } catch {}
            $job.Shell.Dispose()
        }
        $pool.Close()
        $pool.Dispose()
    }
    Write-Host "Passed: $($targets.Count-$failed)   Failed: $failed"
    if(Test-Path -LiteralPath $log) { Write-Host "Results: $log" }
    if($failed) { throw 'Check failed units individually. See the recovery instructions.' }
}

$worker={
    param($target,$image,$build)
    $ErrorActionPreference='Stop'
    $ProgressPreference='SilentlyContinue'
    $batchMode=$true
    [Threading.Thread]::CurrentThread.CurrentUICulture=[Globalization.CultureInfo]::GetCultureInfo('en-US')
    function Write-Host { [Console]::WriteLine("[$($target.Port)] "+($args -join ' ')) }
    # INSERT DEVICE LOOKUP
    # INSERT DEVICE UPDATE
    'Verified'
}
while($true) {
    $rows=@(Get-Instruments)
    Write-Host "Detected $($rows.Count) candidate(s). Up to 10 updates run at once."
    for($i=0;$i -lt $rows.Count;$i++) { Write-Host ($i+1) $rows[$i].Port 'USB' $rows[$i].Serial }
    Write-Host 'Connect only compatible, previously provisioned instruments from the same key batch.'
    Write-Host 'Park all vehicles. Close serial monitors. Use a powered hub and keep USB connected.'
    Write-Host 'WARNING: Full updates erase settings, pairings, calibration, fault logs and unsaved trips.'
    $choice=([string](Read-Host 'Type UPDATE ALL or UPDATE 1,3,COM48. R refreshes. Enter cancels')).Trim()
    if(!$choice) { return }
    if($choice -eq 'R') { continue }
    try { $targets=@(Select-Batch $rows $choice) }
    catch { Write-Host $_.Exception.Message; continue }
    Invoke-Batch $targets $worker $image $build
    break
}
