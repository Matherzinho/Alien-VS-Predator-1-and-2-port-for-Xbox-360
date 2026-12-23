# Roda o AVP2\default.xex no Xenia escondido, sem som, com teto de memoria: se o Xenia passar de -MaxGB, ou o PC ficar com
# menos de 4 GB livres, ele e fechado. Para quando o log casar com -Until (mais -ExtraSec) ou em -MaxSec.
param([string]$Until = 'nunca_casa', [int]$MaxSec = 300, [int]$ExtraSec = 0, [double]$MaxGB = 8, [string]$Dir = 'C:\PortXbox360\AVP2')
Remove-Item "$Dir\default.log", "$Dir\shot_*.tga" -ErrorAction SilentlyContinue
$xa = '--readback_resolve=full', '--mute=true', '--log_level=1', "$Dir\default.xex"
$p = Start-Process C:\xenia-avp\xenia_canary.exe -ArgumentList $xa -WorkingDirectory C:\xenia-avp -WindowStyle Hidden -PassThru
$sw = [Diagnostics.Stopwatch]::StartNew(); $peak = 0; $why = 'tempo'; $hit = -1
while ($sw.Elapsed.TotalSeconds -lt $MaxSec) {
    Start-Sleep -Milliseconds 700
    $p.Refresh()
    if ($p.HasExited) { $why = "saiu ($($p.ExitCode))"; break }
    $gb = [Math]::Max($p.PrivateMemorySize64, $p.WorkingSet64) / 1GB
    if ($gb -gt $peak) { $peak = $gb }
    $free = (New-Object Diagnostics.PerformanceCounter 'Memory', 'Available MBytes').NextValue() / 1024
    if ($gb -gt $MaxGB) { $why = "passou do teto ({0:n1} GB)" -f $gb; break }
    if ($free -lt 4) { $why = "PC com {0:n1} GB livres" -f $free; break }
    if ($hit -lt 0 -and (Test-Path "$Dir\default.log") -and (Select-String -Path "$Dir\default.log" -Pattern $Until -Quiet)) { $hit = $sw.Elapsed.TotalSeconds }
    if ($hit -ge 0 -and $sw.Elapsed.TotalSeconds -gt $hit + $ExtraSec) { $why = 'achou no log'; break }
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
Start-Sleep 1
"fim: {0}; {1:n0}s; pico do Xenia {2:n1} GB" -f $why, $sw.Elapsed.TotalSeconds, $peak
