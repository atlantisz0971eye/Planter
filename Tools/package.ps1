# Packages the game for Windows: builds, cooks and stages it with Unreal's own tool, then copies in the two things
# that are not Unreal assets: the sounds (Audio/) and the mind server (a Node runtime and the forest folder), which
# the game starts for itself (UForestLink::StartOwnServer looks for <project>/Server).
#
#   powershell -ExecutionPolicy Bypass -File Tools\package.ps1                 the whole thing, into Packaged\Windows
#   powershell -ExecutionPolicy Bypass -File Tools\package.ps1 -ServerOnly     only puts the server beside the project
#                                                                             (E:\Planter\Planter\Server), for trying
#                                                                             it with UnrealEditor.exe ... -game
#   powershell -ExecutionPolicy Bypass -File Tools\package.ps1 -Zip            the whole thing, then one zip to send
#   powershell -ExecutionPolicy Bypass -File Tools\package.ps1 -ZipOnly        only zips the package that is there
#                                                                             (Packaged\Planter-Windows-<date>.zip, with
#                                                                             Tools\friends\README.txt put at its top)
#
# What goes into the server folder is a list of names, not "everything but": the forest's .env (the developer's own
# key) and its recordings must never leave this machine.
param(
  [switch]$ServerOnly,
  [switch]$Zip,
  [switch]$ZipOnly,
  [string]$Engine = 'E:\Unreal_Engine\UE_5.8',
  [string]$Forest = (Join-Path (Split-Path (Split-Path $PSScriptRoot)) 'forest'),
  [string]$Node = 'C:\Program Files\nodejs\node.exe',
  [string]$Out = (Join-Path (Split-Path $PSScriptRoot) 'Packaged')
)
$ErrorActionPreference = 'Stop'
$Project = Split-Path $PSScriptRoot

function Copy-Server([string]$To) {
  if (Test-Path $To) { Remove-Item $To -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force "$To\forest" | Out-Null
  Copy-Item $Node "$To\node.exe"
  # Node may be passed on with its licence text beside it. The copy kept in Tools\licenses is the LICENSE file of the
  # version named in node-VERSION.txt beside it; a different Node needs that version's file
  # (https://raw.githubusercontent.com/nodejs/node/<version>/LICENSE).
  $license = Join-Path $PSScriptRoot 'licenses\node-LICENSE.txt'
  if (-not (Test-Path $license)) { throw "the Node licence text is missing: $license" }
  Copy-Item $license "$To\node-LICENSE.txt"
  $has = & $Node --version
  $for = (Get-Content (Join-Path $PSScriptRoot 'licenses\node-VERSION.txt') -TotalCount 1).Trim()
  if ($has -ne $for) { Write-Warning "bundling Node $has, but the licence text kept here is from ${for}: fetch that version's LICENSE" }
  foreach ($name in 'server.js', 'ws.js', 'recorder.js', 'package.json', 'package-lock.json') { Copy-Item (Join-Path $Forest $name) "$To\forest\$name" }
  foreach ($name in 'sim', 'node_modules') { Copy-Item (Join-Path $Forest $name) "$To\forest\$name" -Recurse }
  # (what a copy from a Mac leaves behind, and anything that should not be there)
  Get-ChildItem "$To\forest" -Recurse -Force -File | Where-Object { $_.Name -like '._*' -or $_.Name -eq '.DS_Store' -or $_.Name -like '.env*' -or $_.Extension -eq '.jsonl' } | Remove-Item -Force -Confirm:$false
  $bad = Get-ChildItem $To -Recurse -Force -File | Where-Object { $_.Name -like '.env*' -or $_.Extension -eq '.jsonl' }
  if ($bad) { throw "refusing to go on: $($bad.FullName -join ', ') must not be shipped" }
  '{0}: {1:N0} MB' -f $To, ((Get-ChildItem $To -Recurse -File | Measure-Object Length -Sum).Sum / 1MB)
}

# One zip of the package, to send to someone: everything under a single folder named Planter, with the read-me for
# whoever receives it at the top. Nothing of the player's own may be in it (settings and a pasted key live under
# %LOCALAPPDATA%\Planter, not here, but a Saved folder beside the game would mean something wrote into the package).
function New-PlayerZip([string]$From) {
  if (-not (Test-Path (Join-Path $From 'Planter.exe'))) { throw "there is no package at $From" }
  $bad = Get-ChildItem $From -Recurse -Force | Where-Object { $_.Name -like '.env*' -or $_.Extension -eq '.jsonl' -or $_.Name -eq 'Model.json' -or ($_.PSIsContainer -and $_.Name -eq 'Saved') }
  if ($bad) { throw "refusing to go on: $($bad.FullName -join ', ') must not be shipped" }
  # (as Notepad on any Windows reads it: with a byte order mark and CRLF line ends)
  $words = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'friends\README.txt'), [Text.Encoding]::UTF8) -replace "`r?`n", "`r`n"
  [IO.File]::WriteAllText((Join-Path $From 'README.txt'), $words, (New-Object Text.UTF8Encoding $true))
  Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
  $to = Join-Path (Split-Path $From) ('Planter-Windows-{0}.zip' -f (Get-Date -Format 'yyyy-MM-dd'))
  if (Test-Path $to) { Remove-Item $to -Force -Confirm:$false }
  $zip = [IO.Compression.ZipFile]::Open($to, 'Create')
  try {
    foreach ($file in Get-ChildItem $From -Recurse -Force -File) {
      if ($file.Name -like 'Manifest_*.txt') { continue }
      $name = 'Planter/' + $file.FullName.Substring($From.Length + 1).Replace('\', '/')
      [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $file.FullName, $name, [IO.Compression.CompressionLevel]::Optimal)
    }
  } finally { $zip.Dispose() }
  '{0}: {1:N0} MB' -f $to, ((Get-Item $to).Length / 1MB)
}

if ($ServerOnly) { Copy-Server (Join-Path $Project 'Server'); return }
if ($ZipOnly) { New-PlayerZip (Join-Path $Out 'Windows'); return }

if (Get-Process UnrealEditor -ErrorAction SilentlyContinue) { throw 'close the Unreal editor first' }
& "$Engine\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$Project\Planter.uproject" -noP4 -platform=Win64 -clientconfig=Shipping `
  -build -cook -stage -pak -iostore -prereqs -archive "-archivedirectory=$Out" -nodebuginfo -utf8output
if ($LASTEXITCODE -ne 0) { throw "packaging failed ($LASTEXITCODE)" }

$Game = Join-Path $Out 'Windows\Planter'
if (-not (Test-Path $Game)) { throw "expected the packaged project folder at $Game" }
# (the archive folder is not emptied between runs, and copying a folder onto one that is there puts it inside it)
if (Test-Path (Join-Path $Game 'Audio')) { Remove-Item (Join-Path $Game 'Audio') -Recurse -Force -Confirm:$false }
Copy-Item (Join-Path $Project 'Audio') (Join-Path $Game 'Audio') -Recurse -Force
Copy-Server (Join-Path $Game 'Server')
'{0}: {1:N0} MB in all' -f (Join-Path $Out 'Windows'), ((Get-ChildItem (Join-Path $Out 'Windows') -Recurse -File | Measure-Object Length -Sum).Sum / 1MB)
if ($Zip) { New-PlayerZip (Join-Path $Out 'Windows') }
