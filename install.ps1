# Installs the latest etali release on Windows:
#   powershell -c "irm https://raw.githubusercontent.com/xdainz/Etali/main/install.ps1 | iex"
# Installs to %LOCALAPPDATA%\Programs\etali and adds it to your user PATH.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Invoke-WebRequest is very slow with the progress bar
# GitHub requires TLS 1.2, which Windows PowerShell 5.1 doesn't always enable
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$dir = Join-Path $env:LOCALAPPDATA 'Programs\etali'
$exe = Join-Path $dir 'etali.exe'
New-Item -ItemType Directory -Force -Path $dir | Out-Null

$asset = 'etali-windows-x86_64.exe'
$base = 'https://github.com/xdainz/Etali/releases/latest/download'
Write-Host "Downloading $asset..."
$tmp = Join-Path $dir 'etali.download.exe'  # must end in .exe to run it below
Invoke-WebRequest -UseBasicParsing -OutFile $tmp -Uri "$base/$asset"

# older releases have no SHA256SUMS
try {
    $sums = (Invoke-WebRequest -UseBasicParsing -Uri "$base/SHA256SUMS").Content
} catch {
    $sums = $null
    Write-Host 'note: this release has no SHA256SUMS, skipping checksum verification'
}
if ($sums) {
    if ($sums -is [byte[]]) { $sums = [Text.Encoding]::UTF8.GetString($sums) }
    $expected = foreach ($line in $sums -split "`n") {
        $hash, $name = $line.Trim() -split '\s+', 2
        if ($name -eq $asset -or $name -eq "*$asset") { $hash }
    }
    if ((Get-FileHash -Algorithm SHA256 $tmp).Hash -ne $expected) {
        Remove-Item -Force $tmp
        throw "checksum mismatch for $asset"
    }
}

# checked if minisign is installed; older releases have no signatures
if (Get-Command minisign -ErrorAction SilentlyContinue) {
    $pubkey = 'RWSxOeW8+qSen2qjsMZ0NXdG0tIvzPWy5BsNyoY14RyJBY/T86fAa+n2'
    $sig = "$tmp.minisig"
    try {
        Invoke-WebRequest -UseBasicParsing -OutFile $sig -Uri "$base/$asset.minisig"
    } catch {
        $sig = $null
        Write-Host 'note: this release has no signature, skipping signature verification'
    }
    if ($sig) {
        & minisign -Vm $tmp -x $sig -P $pubkey -q
        $ok = $LASTEXITCODE -eq 0
        Remove-Item -Force $sig
        if (-not $ok) {
            Remove-Item -Force $tmp
            throw "invalid signature for $asset"
        }
    }
}

try { $version = & $tmp --version } catch { $version = $null }
if ($LASTEXITCODE -ne 0 -or $version -notmatch '^Etali v') {
    Remove-Item -Force $tmp
    throw "the downloaded file isn't a working etali"
}
Move-Item -Force $tmp $exe
Write-Host "Installed $version to $exe"

# Read and write the raw registry value so other entries' %VARIABLES% stay unexpanded
$userPath = (Get-Item HKCU:\Environment).GetValue('Path', '', 'DoNotExpandEnvironmentNames')
if (-not (($userPath -split ';') -contains $dir)) {
    $newPath = if ($userPath) { "$userPath;$dir" } else { $dir }
    Set-ItemProperty HKCU:\Environment -Name Path -Value $newPath -Type ExpandString
    Write-Host "Added $dir to your PATH, restart your terminal to use 'etali'."
}
Write-Host "Run 'etali --help' to get started, and 'etali --update' to update."
