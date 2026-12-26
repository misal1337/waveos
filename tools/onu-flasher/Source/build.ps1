param([switch]$Run)
$ErrorActionPreference = 'Stop'
$zig = if ($env:ZIG) { $env:ZIG } else { "$HOME\wcu-tools\zig\zig.exe" }
Set-Location $PSScriptRoot
$out = 'ONU Flasher.exe'
# The small program that reads and writes the UFiber Loco's banks on the ONU itself; the app carries it inside.
$ErrorActionPreference = 'Continue'
& $zig cc -target mips-linux-musleabi '-mcpu=mips32' -static -s '-Wl,--gc-sections' -Os -D_GNU_SOURCE '-D_FILE_OFFSET_BITS=64' -Wall -Wextra -Wno-parentheses -o loco-boot ..\loco-boot\loco-boot.c ..\loco-boot\bank.c 2>&1 | ForEach-Object { "$_" }
if ($LASTEXITCODE -ne 0) { throw "loco-boot: build failed ($LASTEXITCODE)" }
$ErrorActionPreference = 'Stop'
if (-not (Test-Path app.ico)) { & .\make-icon.ps1 }
$a = @('cc','main.c','app.rc','-o',$out,'-O2','-Wall','-Wno-unused-function','-municode','-target','x86_64-windows.win10-gnu',
  '-lgdi32','-luser32','-lshell32','-ladvapi32','-lole32','-ldwmapi','-lbcrypt','-lwinhttp','-lcomdlg32','-luuid',
  '-Wl,/subsystem:windows')
$ErrorActionPreference = 'Continue'
& $zig @a 2>&1 | ForEach-Object { "$_" }
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
New-Item -ItemType Directory -Force ..\release\unsigned | Out-Null; Move-Item $out ..\release\unsigned -Force
Remove-Item 'ONU Flasher.pdb' -ErrorAction SilentlyContinue
"built: $out  $([math]::Round((Get-Item "..\release\unsigned\$out").Length/1KB,1)) KB"
if ($Run) { Start-Process "..\release\unsigned\$out" }
