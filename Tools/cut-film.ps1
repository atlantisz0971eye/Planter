# Cuts the filmed walk down to a minute: a list of (start, length) in seconds of the source, joined with hard cuts.
param([string]$Out = "E:\Planter\Planter\Saved\Shots\planter-one-minute.mp4", [int]$Width = 1920, [int]$Height = 1080)
$ff = "C:\Users\Atlan\AppData\Local\Microsoft\WinGet\Packages\Gyan.FFmpeg_Microsoft.Winget.Source_8wekyb3d8bbwe\ffmpeg-9.1-full_build\bin\ffmpeg.exe"
$src = "C:\Users\Atlan\Videos\NVIDIA\Unreal Engine 5\Unreal Engine 5 2026.11.25 - 02.24.14.01.mp4"
$parts = @(
  @(1.2, 2.8),     # the menu on the wrist
  @(8.8, 5.0),     # her first pages
  @(18.6, 6.0),    # the arm goes down, the walk begins
  @(33.6, 5.0),    # her words; she feels you come
  @(100.0, 4.0),   # a stumble
  @(121.0, 4.0),   # the two waves meet
  @(128.6, 5.6),   # the world bends toward the door
  @(142.5, 4.0),   # held by the trees, the fog reddening
  @(234.0, 4.0),   # "even a shut door remembers the shape of a hand"
  @(279.6, 12.2),  # the fog at its closest, the glow, through the door, she gathers
  @(292.6, 3.4),   # her last words
  @(308.0, 4.2)    # the forest on the ceiling, the yarn
)
$inputs = @(); $filters = @(); $labels = ''; $total = 0.0; $i = 0
foreach ($p in $parts) {
  $inputs += '-ss', ('{0:0.###}' -f $p[0]), '-t', ('{0:0.###}' -f $p[1]), '-i', $src
  $end = '{0:0.###}' -f ($p[1] - 0.05)
  $filters += "[$($i):v]scale=$($Width):$($Height):flags=lanczos,fps=60,setsar=1,format=yuv420p[v$i]"
  $filters += "[$($i):a]aresample=48000,afade=t=in:d=0.05,afade=t=out:st=$($end):d=0.05[a$i]"
  $labels += "[v$i][a$i]"; $total += $p[1]; $i++
}
$fadeAt = '{0:0.###}' -f ($total - 1.2)
$filters += "$($labels)concat=n=$($i):v=1:a=1[vj][aj]"
$filters += "[vj]fade=t=in:d=0.6,fade=t=out:st=$($fadeAt):d=1.2[vo]"
$filters += "[aj]afade=t=in:d=0.6,afade=t=out:st=$($fadeAt):d=1.2[ao]"
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
& $ff -loglevel error -y @inputs -filter_complex ($filters -join ';') -map '[vo]' -map '[ao]' -c:v libx264 -preset medium -crf 18 -c:a aac -b:a 192k -movflags +faststart $Out
"total $total s -> $Out ($([math]::Round((Get-Item $Out).Length / 1MB, 1)) MB)"
