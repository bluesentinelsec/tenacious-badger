# Add badger's bin directory to the current user's PATH, once.
# A new terminal then finds `badger`. The value keeps its registry type, so
# existing %variables% are not expanded and frozen.
param(
    [Parameter(Mandatory = $true)]
    [string] $Bin
)

$ErrorActionPreference = 'Stop'
# Get-Item opens the key read-only, and SetValue then fails. Open it for writing.
$key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment', $true)
if ($null -eq $key) {
    throw 'Cannot open HKCU\Environment for writing.'
}
$current = $key.GetValue('Path', '', 'DoNotExpandEnvironmentNames')
if ($null -eq $current) {
    $current = ''
}
$expanded = [Environment]::ExpandEnvironmentVariables([string] $current)
$present = $false
foreach ($entry in ($expanded -split ';')) {
    if ($entry -eq $Bin) {
        $present = $true
    }
}
if (-not $present) {
    $updated = if ($current) { "$current;$Bin" } else { $Bin }
    $kind = $null
    try {
        $kind = $key.GetValueKind('Path')
    } catch {
        $kind = [Microsoft.Win32.RegistryValueKind]::ExpandString
    }
    $key.SetValue('Path', $updated, $kind)
}
$key.Close()

try {
    if (-not ('TB.PathNotify' -as [type])) {
        Add-Type -Namespace TB -Name PathNotify -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll", SetLastError=true, CharSet=System.Runtime.InteropServices.CharSet.Auto)]
public static extern System.IntPtr SendMessageTimeout(System.IntPtr hWnd, uint Msg, System.UIntPtr wParam, string lParam, uint fuFlags, uint uTimeout, out System.UIntPtr lpdwResult);
'@
    }
    $result = [UIntPtr]::Zero
    [TB.PathNotify]::SendMessageTimeout([IntPtr] 0xffff, 0x001A, [UIntPtr]::Zero, 'Environment', 2, 1000, [ref] $result) | Out-Null
} catch {
    # The registry already holds the directory. A new logon reads it.
}
