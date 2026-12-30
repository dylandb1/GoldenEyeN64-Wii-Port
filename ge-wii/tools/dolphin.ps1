# Shared by the test scripts: runs several Dolphins side by side, each with its own user folder in build\levels.
# The first time, a user folder is copied from dolphin\Dolphin-x64\User, including the virtual SD card with your ROM.
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$out = "$root\ge-wii\build\levels"

# Starts one test. $Lines is the test script (see source\test_script.h), $Pads the number of GameCube controllers.
function Start-Test([int]$Slot, [string]$Name, [string[]]$Lines, [string]$Dol, [int]$Pads = 1, [string[]]$Options = @()) {
    $dir = "$out\user$Slot"
    if (-not (Test-Path $dir)) {
        $user = "$root\dolphin\Dolphin-x64\User"
        New-Item -ItemType Directory -Force "$dir\Load" | Out-Null
        Copy-Item "$user\Config" $dir -Recurse; Copy-Item "$user\Load\WiiSDSync" "$dir\Load" -Recurse
    }
    Get-ChildItem "$dir\Dump\Frames", "$dir\Dump\Audio" -File -ErrorAction Ignore | Remove-Item
    Get-ChildItem "$dir\Logs" -Filter 'dolphin.log' -ErrorAction Ignore | Clear-Content
    [IO.File]::WriteAllLines("$dir\Load\WiiSDSync\goldeneye\test.txt", $Lines)
    # MMU=True makes a wrong address crash, as on a real Wii. EnableCheats=True takes away Dolphin's imitation of the
    # Homebrew Channel: when the game goes back to it, that runs on into random code and looks like a crash of the game.
    $set = @('Core.WiiSDCard=True', 'Core.WiiSDCardEnableFolderSync=True', 'Core.EmulationSpeed=0', 'Core.MMU=True', 'Core.EnableCheats=True',
        'Interface.UsePanicHandlers=False', 'Interface.ConfirmStop=False')
    0..3 | ForEach-Object { $set += "Core.SIDevice$_=$(if ($_ -lt $Pads) { 6 } else { 0 })" }
    $o = @('-b', '-u', "`"$dir`"", '-e', "`"$root\ge-wii\$Dol`"")
    $set + $Options | ForEach-Object { $o += '-C'; $o += if ($_ -match '^GFX') { $_ } else { "Dolphin.$_" } }
    if (-not ($Options -match 'DumpAudio')) { $o += '-C', 'Dolphin.Movie.DumpFrames=True', '-C', 'GFX.Settings.DumpFramesAsImages=True' }
    [pscustomobject]@{ Name = $Name; Dir = $dir; P = Start-Process "$root\dolphin\Dolphin-x64\Dolphin.exe" -PassThru -ArgumentList $o }
}

# A test is over when Dolphin has closed or the game says it has stopped.
function Test-Over($Job) {
    $Job.P.HasExited -or [bool](Get-Content "$($Job.Dir)\Logs\dolphin.log" -Tail 40 -ErrorAction Ignore | Select-String 'game stopped')
}

# Waits until the time is up or all tests are over.
function Wait-Tests($Jobs, [int]$Seconds) {
    $end = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $end -and @($Jobs | Where-Object { -not (Test-Over $_) }).Count) { Start-Sleep -Milliseconds 500 }
    Start-Sleep -Seconds 2 # a crash while stopping counts too
    foreach ($j in $Jobs) { if (-not $j.P.HasExited) { Stop-Process -Id $j.P.Id -Confirm:$false } }
    Start-Sleep -Milliseconds 700
}

# Keeps the log, and reports how far the game got and whether it crashed.
function Get-Report($Job, [string]$Log) {
    Copy-Item "$($Job.Dir)\Logs\dolphin.log" $Log -Force
    $text = Get-Content $Log
    $last = $text | Select-String 'frame (\d+):' | Select-Object -Last 1
    $frame = if ($last) { $last.Matches[0].Groups[1].Value } else { 'none' }
    "$($Job.Name): up to frame $frame, crash $(@($text | Select-String 'CRASH' -CaseSensitive).Count), unknown $(@($text | Select-String ' [1-9]\d* unknown').Count)"
    $text | Select-String 'CRASH|chain' -CaseSensitive | Select-Object -First 4 | ForEach-Object { '  ' + ($_.Line -replace '.*OSREPORT..', '') }
}

# Skips the intro film of a level.
$skipIntro = 'button 200 4 1000', 'button 260 4 1000', 'button 320 4 1000'
