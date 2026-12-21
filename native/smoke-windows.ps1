$ErrorActionPreference = 'Stop'
$exe = Join-Path $PSScriptRoot 'kurocat/windows/OfflineCompanionNative.exe'
$imports = & dumpbin.exe /nologo /imports $exe
if ($LASTEXITCODE -ne 0) { throw 'Cannot inspect executable' }
if ($imports -match '^\s*(winhttp|wininet|urlmon|ws2_32|winhttpcom)\.dll\s*$') {
    throw 'Unexpected network import in offline build'
}
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class CompanionWindows {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    private static extern IntPtr FindWindow(string cls, string title);
    public static IntPtr FindByClass(string cls) { return FindWindow(cls, null); }
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern int GetClassName(IntPtr hwnd, System.Text.StringBuilder result, int length);
    private delegate bool EnumProc(IntPtr hwnd, IntPtr arg);
    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumProc callback, IntPtr arg);
    public static void Inspect(uint child) {
        EnumWindows((hwnd, arg) => {
            uint id;
            GetWindowThreadProcessId(hwnd, out id);
            if (id == child) {
                var name = new System.Text.StringBuilder(256);
                GetClassName(hwnd, name, 256);
                Console.WriteLine("App window {0}: {1}, visible={2}", hwnd, name, IsWindowVisible(hwnd));
            }
            return true;
        }, IntPtr.Zero);
    }
    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr w, out uint pid);
    [DllImport("user32.dll")]
    public static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern bool PostMessage(IntPtr w, uint m, IntPtr wp, IntPtr lp);
}
'@
function Find-CompanionWindow([string]$ClassName, [int]$ProcessId) {
    $window = [CompanionWindows]::FindByClass($ClassName)
    [uint32]$ownerId = 0
    [void][CompanionWindows]::GetWindowThreadProcessId($window, [ref]$ownerId)
    if ($ownerId -ne $ProcessId) { return [IntPtr]::Zero }
    return $window
}
$process = Start-Process -FilePath $exe -ArgumentList '--no-elevate' -PassThru
try {
    for ($n = 0; $n -lt 80; ++$n) {
        if ($process.HasExited) { throw "Premature exit $($process.ExitCode)" }
        $overlay = Find-CompanionWindow 'OfflineCompanionNativeOverlayWindowClass' $process.Id
        $owner = Find-CompanionWindow 'OfflineCompanionNativeTrayOwnerClass' $process.Id
        if ($owner -ne [IntPtr]::Zero -and [CompanionWindows]::IsWindowVisible($overlay)) { break }
        Start-Sleep -Milliseconds 250
    }
    [CompanionWindows]::Inspect($process.Id)
    if ($owner -eq [IntPtr]::Zero -or ![CompanionWindows]::IsWindowVisible($overlay)) {
        throw 'Missing native overlay or tray owner'
    }
    Start-Sleep -Seconds 4
    if ($process.HasExited -or ![CompanionWindows]::IsWindowVisible($overlay)) {
        throw 'Overlay did not remain visible'
    }
    if (![CompanionWindows]::PostMessage($owner, 0x8005, [IntPtr]::Zero, [IntPtr]::Zero)) {
        throw 'Could not request clean exit'
    }
    if (!$process.WaitForExit(15000) -or $process.ExitCode -ne 0) { throw 'Shutdown failed' }
    Write-Host 'PASS: offline imports, native overlay, tray owner, clean exit'
} finally {
    if (!$process.HasExited) { $process.Kill() }
    $process.Dispose()
}
