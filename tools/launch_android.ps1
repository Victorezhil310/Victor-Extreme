param(
    [string]$AvdName = "bfr_test",
    [switch]$Headless
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$ApkPath = Join-Path $Root "releases\VictorExtreme-v1.0-release.apk"
if (-not (Test-Path $ApkPath)) {
    throw "APK not found at $ApkPath. Run .\tools\build_all.ps1 first."
}

$SdkRoot = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$Adb = Join-Path $SdkRoot "platform-tools\adb.exe"
$Emulator = Join-Path $SdkRoot "emulator\emulator.exe"
if (-not (Test-Path $Adb)) {
    $cmd = Get-Command adb -ErrorAction SilentlyContinue
    if ($cmd) { $Adb = $cmd.Source } else { throw "adb.exe not found under $SdkRoot" }
}

function Ensure-AdbDaemon {
    if (-not (Get-Process adb -ErrorAction SilentlyContinue)) {
        [Console]::WriteLine("Starting adb daemon...")
        $o = Join-Path $env:TEMP "vx_adb_out.txt"
        $e = Join-Path $env:TEMP "vx_adb_err.txt"
        Start-Process -FilePath $Adb -ArgumentList "start-server" -RedirectStandardOutput $o -RedirectStandardError $e -WindowStyle Hidden | Out-Null
        Start-Sleep -Seconds 2
    }
}

function Get-OnlineSerials {
    Ensure-AdbDaemon
    $prev = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    $lines = & $Adb devices
    $ErrorActionPreference = $prev
    $res = @()
    foreach ($line in $lines) {
        if ($line -match '^(\S+)\s+device\r?\s*$') {
            $res += $Matches[1]
        }
    }
    return $res
}

[Console]::WriteLine("Checking connected Android devices...")
$serials = @(Get-OnlineSerials | Where-Object { $_ })
[Console]::WriteLine("Connected devices count: $($serials.Count)")
if ($serials.Count -eq 0) {
    if (-not (Test-Path $Emulator)) {
        throw "No Android phone detected and emulator.exe not found under $SdkRoot"
    }
    [Console]::WriteLine("Listing AVDs...")
    $avds = @(& $Emulator -list-avds | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne "" })
    if ($avds.Count -eq 0) {
        throw "No Android phone detected and no AVDs found."
    }
    if (-not ($avds -contains $AvdName)) {
        $AvdName = $avds[0]
    }

    # Clear stale AVD lock files left over from prior unclean shutdowns when no qemu process is running
    $runningQemu = Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match "qemu-system" }
    if (-not $runningQemu) {
        $avdDir = Join-Path $env:USERPROFILE ".android\avd\$AvdName.avd"
        if (Test-Path $avdDir) {
            Get-ChildItem -Path $avdDir -Filter "*.lock" -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force -Confirm:$false -ErrorAction SilentlyContinue
        }
    }

    [Console]::WriteLine("No phone connected - starting Android emulator '$AvdName'...")
    $emuArgs = @("-avd", $AvdName)
    if ($Headless) {
        $emuArgs += @("-no-snapshot-load", "-no-window", "-no-audio", "-gpu", "swiftshader_indirect")
    }
    $emuErr = Join-Path $env:TEMP "vx_emu_stderr.log"
    Remove-Item $emuErr -ErrorAction SilentlyContinue
    $emuProc = Start-Process -FilePath $Emulator -ArgumentList $emuArgs -RedirectStandardError $emuErr -PassThru
    [Console]::WriteLine("Waiting for Android emulator (PID $($emuProc.Id)) to finish booting...")

    $booted = $false
    for ($i = 0; $i -lt 120; $i++) {
        $emuProc.Refresh()
        if ($emuProc.HasExited) {
            $errText = if (Test-Path $emuErr) { (Get-Content $emuErr -Raw -ErrorAction SilentlyContinue) } else { "" }
            throw "Emulator exited prematurely (code $($emuProc.ExitCode)). $errText"
        }
        $serials = @(Get-OnlineSerials | Where-Object { $_ })
        if ($serials.Count -gt 0) {
            $prev = $ErrorActionPreference
            $ErrorActionPreference = "Continue"
            $boot = & $Adb -s $serials[0] shell getprop sys.boot_completed 2>$null
            $ErrorActionPreference = $prev
            if ($LASTEXITCODE -eq 0 -and $boot -and $boot.Trim() -eq "1") {
                $booted = $true
                break
            }
        }
        if ($i -gt 0 -and ($i % 10) -eq 0) {
            [Console]::WriteLine("  still waiting for Android boot ($($i * 2)s)...")
        }
        Start-Sleep -Seconds 2
    }
    if (-not $booted) {
        throw "Timed out waiting 240s for emulator '$AvdName' to boot."
    }
    Start-Sleep -Seconds 2
}

$target = $serials[0]
[Console]::WriteLine("Installing VICTOR EXTREME on $target...")
& $Adb -s $target install -r -d $ApkPath
if ($LASTEXITCODE -ne 0) {
    throw "adb install failed with exit code $LASTEXITCODE"
}
[Console]::WriteLine("Launching VICTOR EXTREME on $target...")
& $Adb -s $target shell am start -W -n "com.victorextreme.racer/.MainActivity"
if ($LASTEXITCODE -ne 0) {
    throw "am start failed with exit code $LASTEXITCODE"
}
[Console]::WriteLine("VICTOR EXTREME is now running on $target!")
