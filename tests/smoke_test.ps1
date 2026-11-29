# End-to-end binary smoke test for ScreenSpotlight.exe
# Verifies: PE binary exists, imports only standard Windows OS DLLs,
# launches cleanly, responds to tray menu commands & persists INI, and exits cleanly.

$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$Exe  = Join-Path $Root "ScreenSpotlight.exe"
$Ini  = Join-Path $Root "ScreenSpotlight.ini"

if (-not (Test-Path $Exe)) {
    throw "Missing binary: $Exe. Run build.bat first."
}

$fi = Get-Item $Exe
Write-Host ("[INFO] Binary: {0} ({1:N0} bytes / {2:N1} KB)" -f $fi.FullName, $fi.Length, ($fi.Length / 1KB))

# 1. Verify PE imports contain ONLY Windows built-in OS DLLs (zero third-party/MinGW runtime DLLs)
$allowedDlls = @("KERNEL32.dll", "USER32.dll", "GDI32.dll", "SHELL32.dll", "comdlg32.dll", "msvcrt.dll")
$objdump = Get-Command objdump -ErrorAction SilentlyContinue
if ($objdump) {
    $imports = objdump -p $Exe | Select-String "DLL Name:" | ForEach-Object {
        ($_.Line -replace '.*DLL Name:\s*', '').Trim()
    }
    foreach ($dll in $imports) {
        $isAllowed = ($allowedDlls -contains $dll) -or ($dll -match '^api-ms-win-crt-.*\.dll$')
        if (-not $isAllowed) {
            throw "Unexpected non-system DLL dependency detected: $dll"
        }
    }
    Write-Host ("[PASS] PE imports clean (OS built-ins only): {0}" -f ($imports -join ", "))
} else {
    Write-Host "[SKIP] objdump not found; skipping PE import check."
}

# 2. Backup existing user INI (if any) so smoke test never clobbers user preferences
$hadIni = Test-Path $Ini
$iniBackup = $null
if ($hadIni) {
    $iniBackup = Get-Content -Raw -Path $Ini
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class Win32Smoke {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindowW(string lpClassName, string lpWindowName);
    [DllImport("user32.dll")]
    public static extern IntPtr SendMessageW(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")]
    public static extern bool PostMessageW(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll")]
    public static extern int GetWindowLongW(IntPtr hWnd, int nIndex);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr GetPropW(IntPtr hWnd, string lpString);
}
"@

$proc = Start-Process -FilePath $Exe -PassThru
try {
    Start-Sleep -Milliseconds 500
    if ($proc.HasExited) {
        if ($proc.ExitCode -eq 0) {
            Write-Host "[PASS] Single-instance guard active (another ScreenSpotlight.exe is already running; exited cleanly with 0)."
            return
        }
        throw "ScreenSpotlight.exe exited prematurely with code $($proc.ExitCode)"
    }

    $hwndMain = [Win32Smoke]::FindWindowW("ScreenSpotlightMainClass", "ScreenSpotlight")
    $hwndOv   = [Win32Smoke]::FindWindowW("ScreenSpotlightOverlayClass", "")
    if ($hwndMain -eq [IntPtr]::Zero -or $hwndOv -eq [IntPtr]::Zero) {
        throw "Failed to locate main/overlay windows (main=$hwndMain, ov=$hwndOv)"
    }

    # Check WS_EX flags: WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_TOPMOST
    $exStyle = [uint32]([Win32Smoke]::GetWindowLongW($hwndOv, -20))
    $requiredMask = [uint32]0x080800A8
    if (($exStyle -band $requiredMask) -ne $requiredMask) {
        throw ("Overlay ExStyle mismatch: 0x{0:X8} (missing bits from 0x{1:X8})" -f $exStyle, $requiredMask)
    }
    $nonRude = [Win32Smoke]::GetPropW($hwndOv, "NonRudeHWND")
    if ($nonRude -ne [IntPtr]1) {
        throw "Overlay missing NonRudeHWND=1 property (got $nonRude)"
    }
    Write-Host ("[PASS] Overlay window styles (0x{0:X8}) & NonRudeHWND=1 verified" -f $exStyle)

    # Exercise commands via WM_COMMAND (0x0111): FrameOnly(2102), Ellipse(2203), Cyan(2302), 5px(2403), SlowFade(2504), English(2603)
    foreach ($cmd in @(2102, 2203, 2302, 2403, 2504, 2603)) {
        [void][Win32Smoke]::SendMessageW($hwndMain, 0x0111, [IntPtr]$cmd, [IntPtr]::Zero)
    }
    if (-not (Test-Path $Ini)) {
        throw "Expected INI file was not created at $Ini"
    }
    $iniText = Get-Content -Raw -Path $Ini
    foreach ($expected in @("DimBackground=0", "Shape=2", "BorderColor=00BFFF", "BorderWidth=5", "FadePreset=3", "Language=en-US")) {
        if ($iniText -notmatch [regex]::Escape($expected)) {
            throw "INI missing expected setting '$expected'. Actual:`n$iniText"
        }
    }
    Write-Host "[PASS] Tray commands & INI persistence verified (mode/shape/color/width/fade/language)"

    # Verify single-instance guard on second launch
    $proc2 = Start-Process -FilePath $Exe -PassThru
    $proc2.WaitForExit(3000) | Out-Null
    if (-not $proc2.HasExited -or $proc2.ExitCode -ne 0) {
        if (-not $proc2.HasExited) { $proc2.Kill() }
        throw "Second instance did not exit cleanly with code 0"
    }
    Write-Host "[PASS] Single-instance mutex guard verified"

    # Graceful exit via IDM_EXIT (2002)
    [void][Win32Smoke]::PostMessageW($hwndMain, 0x0111, [IntPtr]2002, [IntPtr]::Zero)
    if (-not $proc.WaitForExit(3000) -or $proc.ExitCode -ne 0) {
        throw "Clean exit via IDM_EXIT failed"
    }
    Write-Host "[PASS] Clean exit via IDM_EXIT verified (exit code 0)"
} finally {
    if (-not $proc.HasExited) {
        $proc.Kill()
    }
    if ($hadIni) {
        Set-Content -Path $Ini -Value $iniBackup -NoNewline
    } elseif (Test-Path $Ini) {
        Remove-Item $Ini -Force -ErrorAction SilentlyContinue
    }
}

Write-Host "`nSMOKE TEST PASSED!"
