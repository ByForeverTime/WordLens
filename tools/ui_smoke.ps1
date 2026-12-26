param([int]$Rounds = 20)

# WordLens UI smoke test: post WM_HOTKEY to our own message window, toggle F11/F12
# repeatedly, and verify the message loop and overlay stay responsive.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class WordLensSmoke {
    public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lParam);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern int GetClassName(IntPtr hWnd, StringBuilder sb, int maxCount);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT rc);
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")]
    public static extern IntPtr SendMessageTimeout(IntPtr hWnd, uint msg, IntPtr wp, IntPtr lp,
        uint flags, uint timeout, out IntPtr result);
    public static IntPtr Find(string cls) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => {
            var sb = new StringBuilder(256);
            GetClassName(h, sb, 256);
            if (sb.ToString() == cls) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static bool Responds(IntPtr h, uint ms) {
        IntPtr res;
        return SendMessageTimeout(h, 0x0000, IntPtr.Zero, IntPtr.Zero, 0x0002, ms, out res) != IntPtr.Zero;
    }
}
'@

$msgWnd = [WordLensSmoke]::Find("WordLensMsgWnd")
if ($msgWnd -eq [IntPtr]::Zero) { throw "WordLensMsgWnd not found; start WordLens.exe first." }
$overlay = [WordLensSmoke]::Find("WordLensOverlayWnd")
if ($overlay -eq [IntPtr]::Zero) { throw "WordLensOverlayWnd not found." }

$WM_HOTKEY = 0x0312
$failures = 0
for ($i = 0; $i -lt $Rounds; $i++) {
    # slot 0 = F11 总开关, slot 1 = F12 模式切换
    [void][WordLensSmoke]::PostMessage($msgWnd, $WM_HOTKEY, [IntPtr]0, [IntPtr]0)
    [void][WordLensSmoke]::PostMessage($msgWnd, $WM_HOTKEY, [IntPtr]1, [IntPtr]0)
    Start-Sleep -Milliseconds 40
    if (-not [WordLensSmoke]::Responds($msgWnd, 400)) {
        Write-Host "[FAIL] round $i : message loop hung"
        $failures++
    }
    if (-not [WordLensSmoke]::Responds($overlay, 400)) {
        Write-Host "[FAIL] round $i : overlay window hung"
        $failures++
    }
}

# Ensure panel ends up visible (at most two extra F11 presses)
for ($t = 0; $t -lt 2 -and -not [WordLensSmoke]::IsWindowVisible($overlay); $t++) {
    [void][WordLensSmoke]::PostMessage($msgWnd, $WM_HOTKEY, [IntPtr]0, [IntPtr]0)
    Start-Sleep -Milliseconds 200
}
$visible = [WordLensSmoke]::IsWindowVisible($overlay)

# Click-confirm check: down on X area, release elsewhere must NOT hide the panel
$rc = New-Object WordLensSmoke+RECT
[void][WordLensSmoke]::GetClientRect($overlay, [ref]$rc)
$xDown = $rc.Right - 24
$downLp = [IntPtr](($xDown -band 0xFFFF) -bor ((15 -band 0xFFFF) -shl 16))
$upLp = [IntPtr](5 -bor (5 -shl 16))
[void][WordLensSmoke]::PostMessage($overlay, 0x0201, [IntPtr]0, $downLp)
[void][WordLensSmoke]::PostMessage($overlay, 0x0202, [IntPtr]0, $upLp)
Start-Sleep -Milliseconds 150
$afterDragOff = [WordLensSmoke]::IsWindowVisible($overlay)
Write-Host "[ui_smoke] rounds=$Rounds failures=$failures overlay_visible=$visible click_confirm_ok=$afterDragOff"
if ($failures -gt 0 -or -not $visible -or -not $afterDragOff) { exit 1 }
exit 0
