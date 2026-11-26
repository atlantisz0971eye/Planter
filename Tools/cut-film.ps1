# Cuts a filmed walk down to a short film: a list of (start, length[, speed]) in seconds of the source, joined with
# hard cuts. A speed below 1 slows that piece's picture down (0.4 = two and a half times as long). Its sound is NOT
# slowed (stretched sound stutters): the sound simply runs on at its own speed for as long as the slowed picture
# lasts. So that it then runs on unbroken, start the next piece where that sound stops: start + length / speed.
#
#   powershell -ExecutionPolicy Bypass -File Tools\cut-film.ps1                    the newest film (two minutes)
#   powershell -ExecutionPolicy Bypass -File Tools\cut-film.ps1 -Film one-minute   the first one
param([string]$Film = 'two-minutes', [int]$Width = 1920, [int]$Height = 1080)
$ff = "C:\Users\Atlan\AppData\Local\Microsoft\WinGet\Packages\Gyan.FFmpeg_Microsoft.Winget.Source_8wekyb3d8bbwe\ffmpeg-9.1-full_build\bin\ffmpeg.exe"
$films = @{
  # 2026-11-25, filmed from the editor's game window: a 321 s walk, the door found in red fog
  'one-minute' = @{
    Source = "C:\Users\Atlan\Videos\NVIDIA\Unreal Engine 5\Unreal Engine 5 2026.11.25 - 02.24.14.01.mp4"
    Parts = @(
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
  }
  # 2026-11-26, filmed from the packaged game: a 179 s walk. Asked for: the opening, the ending, the arm raised to
  # read her words, and the stumbles (those two are slowed down, or half a second of them would pass unseen).
  'two-minutes' = @{
    Source = "C:\Users\Atlan\Videos\NVIDIA\Planter\Planter 2026.11.26 - 00.07.43.01.mp4"
    Parts = @(
      @(0.4, 2.2),          # the menu on the wrist; BEGIN
      @(3.0, 7.9),          # "It is Yasmine. You made me." ... "I am looking for you."
      @(15.6, 13.4),        # her last page, the arm goes down, raised again to see the dial, into the wood
      @(44.5, 4.5),         # a trunk in the torch, a hand on the bark
      @(53.4, 15.4),        # the arm comes up: three things she says, read as they are typed
      @(68.8, 0.7, 0.4),    # ... and a stumble as it goes down (slowed; its sound runs to 70.55)
      @(70.55, 1.4),        # on
      @(74.6, 4.6),         # "I am threading my voice through the bramble so you can find me"
      @(85.4, 5.55),        # "The brambles loosen their hold", the arm down, walking
      @(90.95, 0.9, 0.4),   # the stumble: both hands thrown forward, the camera into the bark (slowed; sound to 93.2)
      @(93.2, 1.35),        # on
      @(97.7, 3.5),         # "Walk gently through the fog, and I will find your footsteps again"
      @(106.0, 2.0),        # the fog turning red
      @(118.6, 4.8),        # a glance at the wrist; the door and its keeper an arm's length away; gone
      @(129.3, 49.4)        # her words in the red fog, the door ahead, through it; she gathers; her last pages; the ceiling
    )
  }
}
if (-not $films.ContainsKey($Film)) { throw "no film called $Film (there are: $($films.Keys -join ', '))" }
$src = $films[$Film].Source; $parts = $films[$Film].Parts
$Out = "E:\Planter\Planter\Saved\Shots\planter-$Film.mp4"
$inputs = @(); $filters = @(); $labels = ''; $total = 0.0; $i = 0
# Where the sound of one piece runs straight on into the next (see above), the dip between them is only long enough
# to hide a click; elsewhere it is a twentieth of a second each way.
$heard = @(foreach ($p in $parts) { $speed = if ($p.Count -gt 2) { [double]$p[2] } else { 1.0 }; , @([double]$p[0], ([double]$p[0] + $p[1] / $speed)) })
foreach ($p in $parts) {
  $speed = if ($p.Count -gt 2) { [double]$p[2] } else { 1.0 }
  $long = $p[1] / $speed
  $in = if ($i -gt 0 -and [math]::Abs($heard[$i][0] - $heard[$i - 1][1]) -lt 0.002) { 0.004 } else { 0.05 }
  $away = if ($i -lt $parts.Count - 1 -and [math]::Abs($heard[$i + 1][0] - $heard[$i][1]) -lt 0.002) { 0.004 } else { 0.05 }
  # (as much of the source as the piece lasts in the film: all of it is heard, only the first $p[1] seconds are seen)
  $inputs += '-ss', ('{0:0.###}' -f $p[0]), '-t', ('{0:0.###}' -f $long), '-i', $src
  $end = '{0:0.###}' -f ($long - $away)
  $slowV = if ($speed -ne 1.0) { 'trim=duration={0:0.###},setpts=(PTS-STARTPTS)/{1:0.###},' -f $p[1], $speed } else { '' }
  $filters += "[$($i):v]$($slowV)scale=$($Width):$($Height):flags=lanczos,fps=60,setsar=1,format=yuv420p[v$i]"
  $filters += "[$($i):a]aresample=48000,afade=t=in:d=$($in),afade=t=out:st=$($end):d=$($away)[a$i]"
  $labels += "[v$i][a$i]"; $total += $long; $i++
}
$fadeAt = '{0:0.###}' -f ($total - 1.2)
$filters += "$($labels)concat=n=$($i):v=1:a=1[vj][aj]"
$filters += "[vj]fade=t=in:d=0.6,fade=t=out:st=$($fadeAt):d=1.2[vo]"
$filters += "[aj]afade=t=in:d=0.6,afade=t=out:st=$($fadeAt):d=1.2[ao]"
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
& $ff -loglevel error -y @inputs -filter_complex ($filters -join ';') -map '[vo]' -map '[ao]' -c:v libx264 -preset medium -crf 18 -c:a aac -b:a 192k -movflags +faststart $Out
"total $total s -> $Out ($([math]::Round((Get-Item $Out).Length / 1MB, 1)) MB)"
