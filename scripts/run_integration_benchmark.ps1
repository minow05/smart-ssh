# ==============================================================================
# SmartSSH - Automated Integration, Isolation & SMB Transfer Benchmark Script
# Target: Configured Raspberry Pi host (reads %APPDATA%\SmartSSH\smartssh_config.cfg)
# ==============================================================================

param(
    [string]$HostIP = "172.30.0.1",
    [string]$User = "minow",
    [string]$IdentityFile = "$env:USERPROFILE\.ssh\id_ed25519_minow.rpi",
    [string]$HomeDrive = "M:",
    [string]$SharedDrive = "S:",
    [int[]]$SizesMB = @(10, 50, 100),
    [int]$Iterations = 3
)

$ErrorActionPreference = "Continue"

function New-RandomFile {
    param([string]$Path, [int]$SizeMB)
    $chunk = New-Object byte[] (1MB)
    [System.Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($chunk)
    $fs = [System.IO.File]::Open($Path, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
    try {
        for ($i = 0; $i -lt $SizeMB; $i++) {
            $fs.Write($chunk, 0, $chunk.Length)
        }
    } finally {
        $fs.Close()
    }
}

Write-Host "============================================================" -ForegroundColor Cyan
Write-Host " SmartSSH Integration, Isolation & SMB Transfer Benchmark" -ForegroundColor Cyan
Write-Host " Target: $User@$HostIP | Home: $HomeDrive | Shared: $SharedDrive" -ForegroundColor Cyan
Write-Host " Timestamp: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')" -ForegroundColor Cyan
Write-Host "============================================================`n" -ForegroundColor Cyan

# 1. Network Reachability & RTT Latency
Write-Host "[1/5] Network Reachability & ICMP Latency (10 packets)" -ForegroundColor Yellow
$tcp22 = (Test-NetConnection -ComputerName $HostIP -Port 22 -WarningAction SilentlyContinue).TcpTestSucceeded
$tcp445 = (Test-NetConnection -ComputerName $HostIP -Port 445 -WarningAction SilentlyContinue).TcpTestSucceeded
$pings = Test-Connection -ComputerName $HostIP -Count 10 -ErrorAction SilentlyContinue
$pingTimes = $pings | ForEach-Object { if ($_.ResponseTime -ne $null) { $_.ResponseTime } else { $_.Latency } }
$pingStats = $pingTimes | Measure-Object -Minimum -Maximum -Average
Write-Host ("  TCP 22  (SSH):   {0}" -f $tcp22)
Write-Host ("  TCP 445 (SMB):   {0}" -f $tcp445)
if ($pingStats.Count -gt 0) {
    Write-Host ("  ICMP RTT (n={0}): min={1:N2} ms | avg={2:N2} ms | max={3:N2} ms" -f $pingStats.Count, $pingStats.Minimum, $pingStats.Average, $pingStats.Maximum)
} else {
    Write-Host "  ICMP RTT:        no response"
}

# 2. Passwordless SSH Key Authentication & Remote Command Execution
Write-Host "`n[2/5] Passwordless SSH Key Authentication (Ed25519)" -ForegroundColor Yellow
$swSsh = [System.Diagnostics.Stopwatch]::StartNew()
$whoamiOut = & ssh -o BatchMode=yes -o ConnectTimeout=5 -i $IdentityFile "$User@$HostIP" "whoami && hostname && uname -r" 2>&1
$sshExit = $LASTEXITCODE
$swSsh.Stop()
Write-Host ("  SSH BatchMode ExitCode: {0} | Time: {1} ms" -f $sshExit, $swSsh.ElapsedMilliseconds)
Write-Host ("  Remote output:          {0}" -f (($whoamiOut -join " | ").Trim()))

# 3. Functional File Operations on Private (M:) & Shared (S:) Shares
Write-Host "`n[3/5] Functional File Operations (CRUD on Home & Shared Shares)" -ForegroundColor Yellow
$testToken = "SmartSSH_CRUD_$(Get-Date -Format 'yyyyMMdd_HHmmss')"
$homeTestFile = Join-Path "$HomeDrive\" "$testToken.txt"
$sharedTestFile = Join-Path "$SharedDrive\" "$testToken.txt"

$homeCrudOk = $false
try {
    Set-Content -Path $homeTestFile -Value $testToken -NoNewline
    $readBack = Get-Content -Path $homeTestFile -Raw
    $sshVerify = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "cat /home/$User/$testToken.txt" 2>&1
    Remove-Item -Path $homeTestFile -Force
    $stillExists = Test-Path $homeTestFile
    $homeCrudOk = ($readBack -eq $testToken) -and (($sshVerify -join "") -eq $testToken) -and (-not $stillExists)
} catch {
    Write-Host "  Home CRUD error: $_" -ForegroundColor Red
}
Write-Host ("  Private Home ($HomeDrive\) CRUD + SSH consistency: {0}" -f $(if ($homeCrudOk) { "PASS" } else { "FAIL" }))

$sharedCrudOk = $false
try {
    Set-Content -Path $sharedTestFile -Value $testToken -NoNewline
    $readBack = Get-Content -Path $sharedTestFile -Raw
    $sshVerify = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "cat /home/shared/$testToken.txt" 2>&1
    Remove-Item -Path $sharedTestFile -Force
    $stillExists = Test-Path $sharedTestFile
    $sharedCrudOk = ($readBack -eq $testToken) -and (($sshVerify -join "") -eq $testToken) -and (-not $stillExists)
} catch {
    Write-Host "  Shared CRUD error: $_" -ForegroundColor Red
}
Write-Host ("  Shared Drive ($SharedDrive\) CRUD + SSH consistency: {0}" -f $(if ($sharedCrudOk) { "PASS" } else { "FAIL" }))

# 4. User Isolation & Directory Permissions Verification
Write-Host "`n[4/5] User Isolation, Permissions & Quota Check" -ForegroundColor Yellow
$homeLs = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "ls -ld /home/*" 2>&1
Write-Host "  /home/* permissions:"
$homeLs | ForEach-Object { Write-Host "    $_" }

$otherCmd = 'sh -c ''for d in /home/*; do b=$(basename "$d"); if [ "$b" != "' + $User + '" ] && [ "$b" != "shared" ] && [ -d "$d" ]; then echo "$b"; fi; done'''
$otherDirs = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" $otherCmd 2>&1
foreach ($other in $otherDirs) {
    $other = "$other".Trim()
    if (-not [string]::IsNullOrWhiteSpace($other)) {
        $probe = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "sh -c 'ls /home/$other'" 2>&1
        $probeCode = $LASTEXITCODE
        Write-Host ("  Isolation check (ls /home/{0} as {1}): exit={2} -> {3}" -f $other, $User, $probeCode, (($probe -join " ").Trim()))
    }
}

$quotaOut = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "sh -c 'quota -u $User 2>/dev/null || du -sh /home/$User'" 2>&1
Write-Host "  Quota / Disk usage:"
$quotaOut | ForEach-Object { Write-Host "    $_" }

# 5. SMB Data Transfer Benchmark (Write & Read)
Write-Host "`n[5/5] SMB Data Transfer Benchmark on $HomeDrive\ ($Iterations iterations per size)" -ForegroundColor Yellow
Write-Host ("  {0,-10} | {1,-22} | {2,-22}" -f "Size", "Write Avg (MB/s / s)", "Read Avg (MB/s / s)")
Write-Host "  -----------+------------------------+-----------------------"

foreach ($mb in $SizesMB) {
    $localSrc = Join-Path $env:TEMP "smartssh_bench_${mb}MB.bin"
    $remoteDst = Join-Path "$HomeDrive\" "smartssh_bench_${mb}MB.bin"
    $localDst = Join-Path $env:TEMP "smartssh_bench_${mb}MB_read.bin"

    New-RandomFile -Path $localSrc -SizeMB $mb

    $writeSecs = @()
    $readSecs = @()

    for ($i = 1; $i -le $Iterations; $i++) {
        $wt = (Measure-Command { Copy-Item -Path $localSrc -Destination $remoteDst -Force }).TotalSeconds
        $writeSecs += $wt
        $rt = (Measure-Command { Copy-Item -Path $remoteDst -Destination $localDst -Force }).TotalSeconds
        $readSecs += $rt
    }

    $wAvg = ($writeSecs | Measure-Object -Average).Average
    $rAvg = ($readSecs | Measure-Object -Average).Average
    $wSpeed = $mb / $wAvg
    $rSpeed = $mb / $rAvg

    Write-Host ("  {0,-10} | {1,7:N2} MB/s ({2,5:N2} s) | {3,7:N2} MB/s ({4,5:N2} s)" -f "${mb} MB", $wSpeed, $wAvg, $rSpeed, $rAvg)

    Remove-Item -Path $localSrc, $remoteDst, $localDst -Force -ErrorAction SilentlyContinue
}

Write-Host "`nBenchmark completed cleanly." -ForegroundColor Green
