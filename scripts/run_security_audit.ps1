# ==============================================================================
# SmartSSH - Automated Defensive Security & Configuration Verification Script
# Target: Local user's own Raspberry Pi host (defensive audit)
# ==============================================================================

param(
    [string]$HostIP = "172.30.0.1",
    [string]$User = "minow",
    [string]$IdentityFile = "$env:USERPROFILE\.ssh\id_ed25519_minow.rpi"
)

$ErrorActionPreference = "Continue"

Write-Host "============================================================" -ForegroundColor Cyan
Write-Host " SmartSSH Defensive Security & Hardening Verification" -ForegroundColor Cyan
Write-Host " Target: $User@$HostIP" -ForegroundColor Cyan
Write-Host " Timestamp: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')" -ForegroundColor Cyan
Write-Host "============================================================`n" -ForegroundColor Cyan

# 1. Exposed TCP Port Surface Check
Write-Host "[1/6] TCP Attack Surface Check (common ports)" -ForegroundColor Yellow
$nmap = Get-Command nmap -ErrorAction SilentlyContinue
if ($nmap) {
    & nmap -sV -Pn --top-ports 100 $HostIP
} else {
    $portsToCheck = @(21, 22, 23, 53, 80, 139, 443, 445, 3306, 3389, 5432, 8080, 9993)
    foreach ($p in $portsToCheck) {
        $client = New-Object System.Net.Sockets.TcpClient
        try {
            $iar = $client.BeginConnect($HostIP, $p, $null, $null)
            $ok = $iar.AsyncWaitHandle.WaitOne(400, $false)
            if ($ok -and $client.Connected) {
                $client.EndConnect($iar)
                Write-Host ("  Port {0,-5} : OPEN" -f $p) -ForegroundColor Green
            } else {
                Write-Host ("  Port {0,-5} : CLOSED / FILTERED" -f $p)
            }
        } catch {
            Write-Host ("  Port {0,-5} : CLOSED / FILTERED" -f $p)
        } finally {
            $client.Close()
        }
    }
}

# 2. SSH Negotiated Cryptography & Key Verification
Write-Host "`n[2/6] SSH Cryptographic Negotiation (ssh -vv)" -ForegroundColor Yellow
$sshVerbose = & ssh -vv -o BatchMode=yes -o ConnectTimeout=5 -i $IdentityFile "$User@$HostIP" "exit" 2>&1
$sshVerbose | Select-String -Pattern "Remote protocol version|kex: algorithm:|kex: host key algorithm:|kex: server->client cipher:|kex: client->server cipher:|Offering public key:|Server accepts key:|Authenticated to" | ForEach-Object {
    Write-Host "  $($_.Line.Trim())"
}

# 3. Negative SSH Authentication Tests
Write-Host "`n[3/6] Negative SSH Authentication Tests" -ForegroundColor Yellow
$noKeyOut = & ssh -o BatchMode=yes -o PubkeyAuthentication=no -o PasswordAuthentication=no -o ConnectTimeout=5 "$User@$HostIP" "exit" 2>&1
Write-Host ("  Keyless auth attempt (exit={0}): {1}" -f $LASTEXITCODE, (($noKeyOut | Select-Object -Last 1) -join " "))

$rootOut = & ssh -o BatchMode=yes -o ConnectTimeout=5 -i $IdentityFile "root@$HostIP" "exit" 2>&1
Write-Host ("  Root login attempt   (exit={0}): {1}" -f $LASTEXITCODE, (($rootOut | Select-Object -Last 1) -join " "))

# 4. Active SMB Protocol Dialect & Mapping (Windows SMB Client)
Write-Host "`n[4/6] Active SMB Session & Mappings" -ForegroundColor Yellow
Get-ChildItem "M:\" -ErrorAction SilentlyContinue | Out-Null
Get-ChildItem "S:\" -ErrorAction SilentlyContinue | Out-Null
$smbConns = Get-SmbConnection -ErrorAction SilentlyContinue | Where-Object { $_.ServerName -eq $HostIP }
if ($smbConns) {
    $smbConns | Select-Object ServerName, ShareName, UserName, Dialect, Encrypted, NumOpens | Format-Table -AutoSize | Out-String | Write-Host
} else {
    $smbMaps = Get-SmbMapping -ErrorAction SilentlyContinue | Where-Object { $_.RemotePath -like "\\$HostIP\*" }
    if ($smbMaps) {
        $smbMaps | Select-Object LocalPath, RemotePath, Status | Format-Table -AutoSize | Out-String | Write-Host
    } else {
        Write-Host "  (Run as Administrator for Get-SmbConnection dialect details)"
    }
}

# Negative SMB share access check (accessing another user's private share)
$otherShareAccess = Test-Path "\\$HostIP\rachel" -ErrorAction SilentlyContinue
Write-Host ("  Unauthorized SMB share access (\\$HostIP\rachel as $User): accessible={0}" -f $otherShareAccess)

# 5. Remote Service Status & File Permissions
Write-Host "`n[5/6] Remote Service Health & Sensitive File Permissions" -ForegroundColor Yellow
foreach ($svc in @("ssh", "smbd", "zerotier-one", "dnsmasq")) {
    $st = (& ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "systemctl is-active $svc" 2>&1) -join ""
    Write-Host ("  {0,-14}: {1}" -f $svc, $st.Trim())
}

Write-Host "  POSIX permissions:"
$permOut = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "ls -ld /home/* /home/$User/.ssh /home/$User/.ssh/authorized_keys" 2>&1
$permOut | ForEach-Object { Write-Host "    $_" }

# 6. Remote SSH & Samba Hardening Settings Inspection
Write-Host "`n[6/6] Remote SSHD & Samba Effective Security Settings" -ForegroundColor Yellow
$sshdCfg = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "grep -hE 'PermitRootLogin|PubkeyAuthentication|PasswordAuthentication|MaxAuthTries' /etc/ssh/sshd_config /etc/ssh/sshd_config.d/*.conf 2>/dev/null | grep -v '^#'" 2>&1
Write-Host "  sshd_config highlights:"
if ($sshdCfg) { $sshdCfg | ForEach-Object { Write-Host "    $_" } } else { Write-Host "    (using distribution defaults)" }

$smbCfg = & ssh -o BatchMode=yes -i $IdentityFile "$User@$HostIP" "testparm -s 2>/dev/null" 2>&1 | Select-String -Pattern "protocol|encrypt|signing|guest|valid users|create mask|directory mask|^\[.*\]"
Write-Host "  Samba effective config (testparm -s):"
$smbCfg | ForEach-Object { Write-Host "    $($_.Line)" }
Write-Host "  Samba effective config (testparm -s):"
$smbCfg | ForEach-Object { Write-Host "    $_" }

Write-Host "`nSecurity verification completed." -ForegroundColor Green
