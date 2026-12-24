# smoke_test.ps1 - starts DoublePendulum.exe, lets it run, goes to the ball drop (key D), the hardware bench
# (key W) and the circuit lab (key E) and back, closes it as a user would, and checks that it showed its window,
# kept running and ended cleanly (exit code 0). The program writes its settings and its last circuit when it
# closes: the ones there before are put back afterwards.
#
#   powershell -ExecutionPolicy Bypass -File smoke_test.ps1 [-Exe DoublePendulum.exe] [-Seconds 8]
param([string]$Exe = "$PSScriptRoot\DoublePendulum.exe", [int]$Seconds = 8)

$ErrorActionPreference = 'Stop'
$failed   = 0
function Check([bool]$ok, [string]$what) {
    if ($ok) { "  [ OK ] $what" } else { "  [FAIL] $what"; $script:failed++ }
}

Add-Type -Namespace Smoke -Name Window -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")]
public static extern bool PostMessageW(System.IntPtr window, uint message, System.IntPtr key, System.IntPtr info);
'@

$folder = Join-Path $env:APPDATA 'Double Pendulum'
$saved  = @{}
foreach ($name in 'settings.ini', 'last.circuit') {
    $file = Join-Path $folder $name
    $saved[$file] = if (Test-Path $file) { [IO.File]::ReadAllBytes($file) } else { $null }
}

"Smoke test: $Exe"
$p = Start-Process -FilePath $Exe -PassThru
try {
    $shown = $false
    for ($i = 0; $i -lt 40 -and -not $shown; $i++) {
        Start-Sleep -Milliseconds 250
        $p.Refresh()
        $shown = $p.MainWindowHandle -ne [IntPtr]::Zero -and $p.MainWindowTitle -like 'Double Pendulum*'
    }
    Check $shown "its window opens (""$($p.MainWindowTitle)"")"
    Start-Sleep -Seconds $Seconds
    $p.Refresh()
    Check (-not $p.HasExited) "it is still running after $Seconds s"
    if (-not $p.HasExited) {
        $cpu = $p.TotalProcessorTime.TotalSeconds
        Check ($cpu -gt 0.2) ("it is drawing: {0:N1} s of CPU time" -f $cpu)
        foreach ($step in ('D', 'the ball drop'), ('D', 'back at the pendulum'), ('W', 'the hardware bench'), ('W', 'back again'),
                          ('E', 'the circuit lab'), ('E', 'back from the lab')) {
            $key, $where = $step  # 0x100: a key goes down
            [void][Smoke.Window]::PostMessageW($p.MainWindowHandle, 0x100, [IntPtr][int][char]$key, [IntPtr]1)
            Start-Sleep -Seconds 3
            $p.Refresh()
            if ($p.HasExited) { Check $false "${where}: it is still running"; break }
            $before = $cpu
            $cpu    = $p.TotalProcessorTime.TotalSeconds
            Check ($cpu - $before -gt 0.05) ("${where}: it is drawing, {0:N1} s of CPU time" -f ($cpu - $before))
        }
    }
    if (-not $p.HasExited) {
        [void]$p.CloseMainWindow()
        $ended = $p.WaitForExit(10000)
        Check $ended 'it closes when asked, within 10 s'
        if ($ended) { Check ($p.ExitCode -eq 0) "it ends cleanly (exit code $($p.ExitCode))" }
    }
} finally {
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    foreach ($file in $saved.Keys) {
        if ($null -ne $saved[$file]) { [IO.File]::WriteAllBytes($file, $saved[$file]) }
        elseif (Test-Path $file) { Remove-Item $file }
    }
    if ((Test-Path $folder) -and -not (Get-ChildItem $folder -Force)) { Remove-Item $folder }
}
if ($failed -eq 0) { 'Smoke test passed.'; exit 0 } else { "Smoke test FAILED ($failed)."; exit 1 }
