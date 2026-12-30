# WordLens Settings UI smoke test (ASCII-only for PowerShell 5.1 compatibility).
# Opens the settings dialog via the overlay [settings] button, cycles tabs,
# clicks Save & Close, and verifies settings.json + user wordbook template.
param([int]$TimeoutMs = 8000)

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class WLSettingsSmoke {
    public delegate bool EnumWindowsProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumWindowsProc cb, IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll", EntryPoint="SendMessageW", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageText(IntPtr h, uint m, IntPtr w, StringBuilder l);
    public static IntPtr Find(string cls) {
        IntPtr r = IntPtr.Zero;
        EnumWindows((h,l) => {
            var s = new StringBuilder(256); GetClassName(h, s, 256);
            if (s.ToString() == cls) { r = h; return false; }
            return true;
        }, IntPtr.Zero);
        return r;
    }
    public static int CountChildren(IntPtr parent) {
        int n = 0;
        EnumChildWindows(parent, (h,l) => { ++n; return true; }, IntPtr.Zero);
        return n;
    }
}
'@

function Wait-Window([string]$cls, [int]$ms) {
    $deadline = (Get-Date).AddMilliseconds($ms)
    while ((Get-Date) -lt $deadline) {
        $h = [WLSettingsSmoke]::Find($cls)
        if ($h -ne [IntPtr]::Zero) { return $h }
        Start-Sleep -Milliseconds 100
    }
    return [IntPtr]::Zero
}

$overlay = Wait-Window "WordLensOverlayWnd" $TimeoutMs
if ($overlay -eq [IntPtr]::Zero) { Write-Host "[settings_smoke] overlay not found"; exit 1 }

# Enable & show panel if hidden (WM_HOTKEY slot 0 = F11), then click [settings].
$msgWnd = Wait-Window "WordLensMsgWnd" $TimeoutMs
if ($msgWnd -eq [IntPtr]::Zero) { Write-Host "[settings_smoke] message window not found"; exit 1 }
if (-not [WLSettingsSmoke]::IsWindowVisible($overlay)) {
    $WM_HOTKEY = 0x0312
    [void][WLSettingsSmoke]::PostMessage($msgWnd, $WM_HOTKEY, [IntPtr]0, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 250
}

# Click [settings] in overlay title bar (center = width - 62 at 96 DPI), and release in the same region.
$rect = New-Object WLSettingsSmoke+RECT
[void][WLSettingsSmoke]::GetWindowRect($overlay, [ref]$rect)
$settingsX = ($rect.Right - $rect.Left) - 62
$WM_LBUTTONDOWN = 0x0201
$WM_LBUTTONUP = 0x0202
[void][WLSettingsSmoke]::PostMessage($overlay, $WM_LBUTTONDOWN, [IntPtr]1, [IntPtr]((15 -shl 16) -bor $settingsX))
[void][WLSettingsSmoke]::PostMessage($overlay, $WM_LBUTTONUP, [IntPtr]0, [IntPtr]((15 -shl 16) -bor $settingsX))

$dlg = Wait-Window "WordLensSettingsWnd" $TimeoutMs
if ($dlg -eq [IntPtr]::Zero) { Write-Host "[settings_smoke] settings dialog not found"; exit 1 }

# SettingsDialog::show() creates the top-level window before buildUi(), so wait for controls.
$deadline = (Get-Date).AddMilliseconds($TimeoutMs)
do {
    $tab = [WLSettingsSmoke]::GetDlgItem($dlg, 1000)
    $children0 = [WLSettingsSmoke]::CountChildren($dlg)
    if ($tab -ne [IntPtr]::Zero -and $children0 -gt 20) { break }
    Start-Sleep -Milliseconds 50
} while ((Get-Date) -lt $deadline)
$opacityEdit = [WLSettingsSmoke]::GetDlgItem($dlg, 1007)
$clsBuf = New-Object System.Text.StringBuilder 128
[void][WLSettingsSmoke]::GetClassName($opacityEdit, $clsBuf, 128)
# GetWindowText cannot read controls across processes; WM_GETTEXT is marshaled by Windows.
$valBuf = New-Object System.Text.StringBuilder 32
[void][WLSettingsSmoke]::SendMessageText($opacityEdit, 0x000D, [IntPtr]32, $valBuf)
$opacityVal = 0
$opacityOk = ($opacityEdit -ne [IntPtr]::Zero -and $clsBuf.ToString() -eq "Edit" -and
              [int]::TryParse($valBuf.ToString(), [ref]$opacityVal) -and
              $opacityVal -ge 50 -and $opacityVal -le 100)
$numbersGone = ([WLSettingsSmoke]::GetDlgItem($dlg, 1006) -eq [IntPtr]::Zero)
if ($tab -eq [IntPtr]::Zero) { Write-Host "[settings_smoke] tab control not found"; exit 1 }

# Real tab clicks generate TCN_SELCHANGE (TCM_SETCURSEL alone does not).
$WM_LBUTTONDOWN = 0x0201
$WM_LBUTTONUP = 0x0202
$TCM_GETCURSEL = 0x130B
$tabSwitchOk = $true
foreach ($pair in @(@(1, 140), @(2, 215), @(0, 55))) {
    $x = $pair[1]
    [void][WLSettingsSmoke]::PostMessage($tab, $WM_LBUTTONDOWN, [IntPtr]1, [IntPtr]((14 -shl 16) -bor $x))
    [void][WLSettingsSmoke]::PostMessage($tab, $WM_LBUTTONUP, [IntPtr]0, [IntPtr]((14 -shl 16) -bor $x))
    Start-Sleep -Milliseconds 120
    $sel = [int][WLSettingsSmoke]::SendMessage($tab, $TCM_GETCURSEL, [IntPtr]::Zero, [IntPtr]::Zero)
    if ($sel -ne $pair[0]) { $tabSwitchOk = $false }
}

# Click Save (id 1041): should save without closing the dialog.
$save = [WLSettingsSmoke]::GetDlgItem($dlg, 1041)
$BM_CLICK = 0x00F5
[void][WLSettingsSmoke]::SendMessage($save, $BM_CLICK, [IntPtr]::Zero, [IntPtr]::Zero)
Start-Sleep -Milliseconds 300
$staysOpen = [WLSettingsSmoke]::IsWindow($dlg)
# Close dialog via WM_CLOSE.
[void][WLSettingsSmoke]::PostMessage($dlg, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
Start-Sleep -Milliseconds 250
$closed = -not [WLSettingsSmoke]::IsWindow($dlg)

$dataDir = Join-Path $env:LOCALAPPDATA "WordLens"
$ini = Join-Path $dataDir "settings.json"
$wb = Join-Path $dataDir "user_wordbook.tsv"
$iniText = if (Test-Path $ini) { Get-Content $ini -Raw -Encoding UTF8 } else { "" }
$keys = @("enable_log=", "log_path=", "log_level=", "log_max_kb=", "wordbook_path=",
          "toggle_key=", "mode_key=", "click_to_copy=", "opacity=", "tick_interval_ms=",
          "uia_poll_ms=", "uia_idle_ms=", "empty_hold_ticks=", "idle_clear_ms=", "gloss_limit=")
$missing = @($keys | Where-Object { $iniText -notmatch [regex]::Escape($_) })
$wbText = if (Test-Path $wb) { Get-Content $wb -Raw -Encoding UTF8 } else { "" }
$templateOk = ($wbText.Contains("#zh2en") -and $wbText.Contains("#en2zh"))

Write-Host "[settings_smoke] children=$children0 tab_switch=$tabSwitchOk save_stays_open=$staysOpen closed=$closed missing_keys=$($missing.Count) opacity_edit=$opacityOk($opacityVal) numbers_removed=$numbersGone wordbook_template=$templateOk"
if (-not $tabSwitchOk -or -not $staysOpen -or -not $closed -or $missing.Count -gt 0 -or -not $opacityOk -or -not $numbersGone -or -not $templateOk) { exit 1 }
