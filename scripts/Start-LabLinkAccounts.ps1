# Run from Windows PowerShell on the VirtualBox host.
param([switch]$Local)
$ErrorActionPreference='Stop'
$target='gzm@192.168.56.10'
$command='sudo python3 -I /home/gzm/lablink-accounts/lablink_accounts.py'
if (!$Local) {
    $a=Read-Host 'Your Windows Wi-Fi IPv4'
    $b=Read-Host 'Teammate Windows Wi-Fi IPv4'
    foreach ($ip in @($a,$b)) {
        if ($ip -notmatch '^\d{1,3}(\.\d{1,3}){3}$' -or ([ipaddress]$ip).ToString() -ne $ip) {
            throw 'Invalid IPv4'
        }
    }
    $command="sudo python3 -I /home/gzm/lablink-accounts/lablink2.py accounts $a $b"
}
$dir=Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
$stage=Join-Path $dir 'lablink-accounts'
New-Item -ItemType Directory -Path $stage -Force | Out-Null
try {
    foreach ($file in @('lablink2.py','lablink_accounts.py')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $stage
    }
    scp.exe -r "$stage" 'gzm@192.168.56.10:/home/gzm/'
    if ($LASTEXITCODE -ne 0) { throw 'Upload failed. Check the VM and SSH.' }
} finally {
    foreach ($file in @('lablink2.py','lablink_accounts.py')) {
        $path=Join-Path $stage $file
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    [IO.Directory]::Delete($stage)
    [IO.Directory]::Delete($dir)
}
ssh.exe -t $target $command
if ($LASTEXITCODE -ne 0) { Write-Warning 'Session ended. Check that local mode is restored.' }
