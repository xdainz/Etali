# Installs the latest etali release on Windows:
#   powershell -c "irm https://raw.githubusercontent.com/xdainz/Etali/main/install.ps1 | iex"
# Installs to %LOCALAPPDATA%\Programs\etali and adds it to your user PATH.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Invoke-WebRequest is very slow with the progress bar

$dir = Join-Path $env:LOCALAPPDATA 'Programs\etali'
$exe = Join-Path $dir 'etali.exe'
New-Item -ItemType Directory -Force -Path $dir | Out-Null

Write-Host 'Downloading etali-windows-x86_64.exe...'
$tmp = "$exe.download"
Invoke-WebRequest -UseBasicParsing -OutFile $tmp `
    -Uri 'https://github.com/xdainz/Etali/releases/latest/download/etali-windows-x86_64.exe'
Move-Item -Force $tmp $exe

$version = & $exe --version
Write-Host "Installed $version to $exe"

$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
if (-not (($userPath -split ';') -contains $dir)) {
    $newPath = if ($userPath) { "$userPath;$dir" } else { $dir }
    [Environment]::SetEnvironmentVariable('Path', $newPath, 'User')
    Write-Host "Added $dir to your PATH, restart your terminal to use 'etali'."
}
Write-Host "Run 'etali --help' to get started, and 'etali --update' to update."
