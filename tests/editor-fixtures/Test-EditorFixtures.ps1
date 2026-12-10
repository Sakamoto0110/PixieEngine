<#
  Opens each fixture project in PixieEditor against an installed Engine SDK, presses Play through the Editor's own
  scripted option (--do play), and checks what the run reports. Needs PowerShell 7 on Windows with an OpenGL 4.5 desktop.

  It never writes into a fixture: each one is copied (without bin/) into -WorkDir first.
  Per fixture it checks:
    exit        the Editor exits 0
    no-errors   no "[error]" line on its log
    opened      the log says the project opened
    entities    "After play: N entities" is at least 1 and not more than the scene holds
    simulated   "Simulated S s in K steps" with S >= 60% of -PlaySeconds and K > 0
    screenshot  a PNG of at least 10 KB was written
    unchanged   the copied project still equals the source (line endings ignored)
    motion      (only fixtures with RigidBody2D) a dynamic body's exact Shape colour moved at least 8 px between a
                1 s and a -PlaySeconds s capture of the viewport (or left the view)
  Exit code: number of failed checks (0 = all passed). Results: <WorkDir>/results.json

  The Editor build and the SDK must share the native C API version (the Editor refuses an SDK otherwise, and this test
  then fails every check). Fixtures must be projects without project C++ code, or projects the Editor can build with
  that SDK. Side effects: a window opens for each run; the Editor builds under %TEMP%\PixieEditor; it rewrites
  %APPDATA%\PixieEditor\imgui.ini, which this script saves first and puts back at the end. --recent off keeps the
  recent-projects list untouched.

  Example, from a PowerShell 7 prompt in the PixieEngine checkout (run it there, not through "pwsh -File", which does
  not split a comma-separated -Fixture list):
    ./tests/editor-fixtures/Test-EditorFixtures.ps1 `
        -Editor C:/tools/PixieEditor/PixieEditor.exe -Sdk C:/sdk/public `
        -Fixture samples/bounce-lab, samples/physics-lab -WorkDir C:/work/editor-fixtures
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Editor,
    [Parameter(Mandatory)][string]$Sdk,
    [Parameter(Mandatory)][string[]]$Fixture,
    [Parameter(Mandatory)][string]$WorkDir,
    [int]$PlaySeconds = 8,
    [int]$TimeoutSeconds = 240
)
$ErrorActionPreference = 'Stop'
if (-not $IsWindows) { throw 'This test drives the Windows Editor.' }
foreach ($p in $Editor, $Sdk) { if (-not (Test-Path -LiteralPath $p)) { throw "Missing: $p" } }
if (-not (Test-Path -LiteralPath (Join-Path $Sdk 'sdk.json'))) { throw "Not an SDK root (no sdk.json): $Sdk" }
$null = New-Item -ItemType Directory -Force -Path $WorkDir
Add-Type -AssemblyName PresentationCore, WindowsBase
Add-Type -TypeDefinition @'
public static class ColorStats {
    // Pixel count and centroid of the pixels within tol of (r,g,b) inside the rectangle: { count, cx, cy }.
    public static double[] Of(byte[] p, int w, int x0, int y0, int x1, int y1, int r, int g, int b, int tol) {
        long n = 0, sx = 0, sy = 0;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            int i = (y * w + x) * 4;
            if (System.Math.Abs(p[i+2] - r) <= tol && System.Math.Abs(p[i+1] - g) <= tol && System.Math.Abs(p[i] - b) <= tol) { n++; sx += x; sy += y; }
        }
        return n == 0 ? new double[] { 0, 0, 0 } : new double[] { n, (double)sx / n, (double)sy / n };
    }
}
'@
function Read-Png([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        $frame = [Windows.Media.Imaging.PngBitmapDecoder]::new($stream, 'PreservePixelFormat', 'OnLoad').Frames[0]
        $conv = [Windows.Media.Imaging.FormatConvertedBitmap]::new($frame, [Windows.Media.PixelFormats]::Bgra32, $null, 0)
        $bytes = [byte[]]::new($conv.PixelWidth * $conv.PixelHeight * 4)
        $conv.CopyPixels($bytes, $conv.PixelWidth * 4, 0)
        [pscustomobject]@{ Width = $conv.PixelWidth; Height = $conv.PixelHeight; Bytes = $bytes }
    } finally { $stream.Dispose() }
}
function Invoke-Editor([string]$Project, [int]$Quit, [string]$Png, [string]$LogBase) {
    $args = @('--sdk', $Sdk, '--project', $Project, '--recent', 'off', '--do', 'play', '--quit-after', "$Quit", '--screenshot', $Png)
    $started = Get-Date
    $p = Start-Process -FilePath $Editor -ArgumentList $args -PassThru -RedirectStandardOutput "$LogBase.out.log" -RedirectStandardError "$LogBase.err.log"
    $timedOut = -not $p.WaitForExit($TimeoutSeconds * 1000)
    if ($timedOut) { & taskkill /PID $p.Id /T /F | Out-Null }
    [pscustomobject]@{ ExitCode = $(if ($timedOut) { -1 } else { $p.ExitCode }); TimedOut = $timedOut
        Seconds = [math]::Round(((Get-Date) - $started).TotalSeconds, 1); Log = (Get-Content -LiteralPath "$LogBase.err.log" -ErrorAction SilentlyContinue) }
}
function Normalize([string]$Path) { [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes(([IO.File]::ReadAllText($Path)).Replace("`r`n", "`n")))) }

$results = [System.Collections.Generic.List[object]]::new()
# Every Editor run rewrites %APPDATA%\PixieEditor\imgui.ini (the dock layout). Put the user's file back afterwards.
$layout = Join-Path $env:APPDATA 'PixieEditor\imgui.ini'
$layoutBackup = Join-Path $WorkDir 'imgui.ini.backup'
$hadLayout = Test-Path -LiteralPath $layout
if ($hadLayout) { Copy-Item -LiteralPath $layout -Destination $layoutBackup -Force }
try {
foreach ($source in $Fixture) {
    $source = (Resolve-Path -LiteralPath $source).Path
    $name = Split-Path -Leaf $source
    $checks = [ordered]@{}
    $note = [ordered]@{}
    $projectFile = Get-ChildItem -LiteralPath $source -Filter '*.pixie' -File | Select-Object -First 1
    if (-not $projectFile) { throw "No .pixie project file in $source" }
    $startScene = (Get-Content -Raw -LiteralPath $projectFile.FullName | ConvertFrom-Json).startScene
    $scene = Get-Content -Raw -LiteralPath (Join-Path $source $startScene) | ConvertFrom-Json
    $sceneEntities = @($scene.entities).Count
    $dynamic = [bool](@($scene.entities | Where-Object { $_.components.RigidBody2D }).Count)

    $copy = Join-Path $WorkDir "$name\project"
    if (Test-Path -LiteralPath $copy) { Remove-Item -LiteralPath $copy -Recurse -Force }
    $null = New-Item -ItemType Directory -Force -Path (Split-Path $copy)
    & robocopy $source $copy /E /XD bin /NFL /NDL /NJH /NJS /NP | Out-Null
    $out = Join-Path $WorkDir "$name\out"; $null = New-Item -ItemType Directory -Force -Path $out

    $a = Invoke-Editor $copy $PlaySeconds (Join-Path $out 'play.png') (Join-Path $out 'play')
    $log = $a.Log
    $checks.exit = ($a.ExitCode -eq 0 -and -not $a.TimedOut)
    $checks.'no-errors' = (@($log | Where-Object { $_ -match '^\[error\]' }).Count -eq 0)
    $checks.opened = [bool]($log | Where-Object { $_ -match '^\[info\] Opened ' })
    $entityLine = $log | Where-Object { $_ -match 'After play: (\d+) entities' } | Select-Object -First 1
    $n = if ($entityLine -match 'After play: (\d+) entities') { [int]$Matches[1] } else { -1 }
    $checks.entities = ($n -ge 1 -and $n -le $sceneEntities)
    $simLine = $log | Where-Object { $_ -match 'Simulated ([\d.]+) s in (\d+) steps' } | Select-Object -First 1
    $sim = 0.0; $steps = 0
    if ($simLine -match 'Simulated ([\d.]+) s in (\d+) steps') { $sim = [double]::Parse($Matches[1], [Globalization.CultureInfo]::InvariantCulture); $steps = [int]$Matches[2] }
    $checks.simulated = ($steps -gt 0 -and $sim -ge 0.6 * $PlaySeconds)
    $png = Join-Path $out 'play.png'
    $checks.screenshot = ((Test-Path -LiteralPath $png) -and (Get-Item -LiteralPath $png).Length -ge 10KB)

    $changed = foreach ($f in Get-ChildItem -LiteralPath $copy -Recurse -File -Force) {
        $rel = $f.FullName.Substring($copy.Length + 1); $o = Join-Path $source $rel
        if (-not (Test-Path -LiteralPath $o)) { "new:$rel" } elseif ((Normalize $f.FullName) -ne (Normalize $o)) { "changed:$rel" }
    }
    $checks.unchanged = (@($changed).Count -eq 0)

    # Motion: follow the exact Shape colour of dynamic bodies between a 1 s and a late capture. A pixel diff is not used:
    # static shapes already differ by about 1% between two captures of the same frozen scene.
    $tracked = @()
    if ($dynamic) {
        $b = Invoke-Editor $copy 1 (Join-Path $out 'early.png') (Join-Path $out 'early')
        if ($b.ExitCode -eq 0 -and (Test-Path -LiteralPath (Join-Path $out 'early.png')) -and $checks.screenshot) {
            $early = Read-Png (Join-Path $out 'early.png'); $late = Read-Png $png
            $x1 = [math]::Min($late.Width, 1218); $y1 = [math]::Min($late.Height, 898)   # viewport panel only
            $colorKey = { param($e) ($e.components.Shape.color[0..2] -join ',') }
            $withShape = @($scene.entities | Where-Object { $_.components.Shape.color })
            $dyn = @($withShape | Where-Object { $_.components.RigidBody2D -and ($null -eq $_.components.RigidBody2D.type -or $_.components.RigidBody2D.type -eq 'Dynamic') })
            $unique = @($dyn | Where-Object { $k = & $colorKey $_; @($withShape | Where-Object { (& $colorKey $_) -eq $k }).Count -eq 1 })
            foreach ($e in @(if ($unique.Count) { $unique } else { $dyn }) | Select-Object -First 4) {
                $c = $e.components.Shape.color
                $s0 = [ColorStats]::Of($early.Bytes, $early.Width, 322, 150, $x1, $y1, $c[0], $c[1], $c[2], 6)
                $s1 = [ColorStats]::Of($late.Bytes, $late.Width, 322, 150, $x1, $y1, $c[0], $c[1], $c[2], 6)
                if ($s0[0] -lt 20) { $tracked += [pscustomobject]@{ body = $e.name; visibleEarly = $false; movedPx = $null; moved = $false; note = 'not visible in the early capture' }; continue }
                $dist = if ($s1[0] -lt 20) { [double]::PositiveInfinity } else { [math]::Sqrt([math]::Pow($s1[1] - $s0[1], 2) + [math]::Pow($s1[2] - $s0[2], 2)) }
                $tracked += [pscustomobject]@{ body = $e.name; visibleEarly = $true; movedPx = $(if ([double]::IsInfinity($dist)) { 'left the view' } else { [math]::Round($dist, 1) }); moved = ($dist -ge 8); note = '' }
            }
        }
        $checks.motion = (@($tracked | Where-Object moved).Count -gt 0)
    }
    $note = [ordered]@{ sceneEntities = $sceneEntities; entitiesAfterPlay = $n; simulatedSeconds = $sim; steps = $steps; editorSeconds = $a.Seconds
                        trackedBodies = @($tracked); projectChanges = @($changed) }
    $failed = @($checks.GetEnumerator() | Where-Object { -not $_.Value } | ForEach-Object Key)
    $results.Add([pscustomobject]@{ fixture = $name; passed = ($failed.Count -eq 0); failedChecks = $failed; checks = $checks; details = $note })
    $motionText = if ($tracked.Count) { '  moved: ' + ((@($tracked | Where-Object { $_.moved } | ForEach-Object { "$($_.body) $($_.movedPx)px" })) -join ', ') } else { '' }
    '{0,-22} {1}  entities {2}/{3}  sim {4}s/{5} steps{6}{7}' -f $name, $(if ($failed.Count) { 'FAIL' } else { 'pass' }), $n, $sceneEntities, $sim, $steps,
        $motionText, $(if ($failed.Count) { "  failed: $($failed -join ', ')" } else { '' })
}
} finally {
    if ($hadLayout) { Copy-Item -LiteralPath $layoutBackup -Destination $layout -Force }
    elseif (Test-Path -LiteralPath $layout) { Remove-Item -LiteralPath $layout -Force }
}
$report = [ordered]@{ editor = $Editor; sdk = $Sdk; playSeconds = $PlaySeconds; when = (Get-Date).ToString('o'); results = $results }
$report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $WorkDir 'results.json') -Encoding utf8
$failedCount = @($results | Where-Object { -not $_.passed }).Count
"fixtures: $($results.Count), failed: $failedCount  (details: $(Join-Path $WorkDir 'results.json'))"
exit $failedCount
