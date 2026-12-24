param([switch]$Run)
$ErrorActionPreference = 'Stop'
$zig = "$HOME\wcu-tools\zig\zig.exe"
Set-Location $PSScriptRoot
$out = 'Wave Fiber Flasher.exe'
if (-not (Test-Path app.ico)) { & .\make-icon.ps1 }
$a = @('cc','main.c','app.rc','-o',$out,'-O2','-Wall','-Wno-unused-function','-municode','-target','x86_64-windows.win10-gnu',
  '-lgdi32','-luser32','-lshell32','-ladvapi32','-lole32','-ldwmapi','-lbcrypt','-lwinhttp','-lcomdlg32','-luuid',
  '-Wl,/subsystem:windows')
$ErrorActionPreference = 'Continue'
& $zig @a 2>&1 | ForEach-Object { "$_" }
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
New-Item -ItemType Directory -Force ..\release\unsigned | Out-Null; Move-Item $out ..\release\unsigned -Force
Remove-Item 'Wave Fiber Flasher.pdb' -ErrorAction SilentlyContinue
"built: $out  $([math]::Round((Get-Item "..\release\unsigned\$out").Length/1KB,1)) KB"
if ($Run) { Start-Process "..\release\unsigned\$out" }
