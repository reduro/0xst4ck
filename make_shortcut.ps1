Copy-Item "C:\Serveur\clemtout-launcher-v2\src-tauri\target\release\clemtout-launcher.exe" -Destination "C:\Serveur\clemtout-launcher-v2\Clemtout-Launcher.exe" -Force
$desktop = [Environment]::GetFolderPath("Desktop")
$shortcutPath = Join-Path $desktop "Clemtout Launcher.lnk"
$wsh = New-Object -ComObject WScript.Shell
$shortcut = $wsh.CreateShortcut($shortcutPath)
$shortcut.TargetPath = "C:\Serveur\clemtout-launcher-v2\Clemtout-Launcher.exe"
$shortcut.WorkingDirectory = "C:\Serveur\clemtout-launcher-v2"
$shortcut.Save()
Write-Output "Shortcut ready on Desktop: $shortcutPath"
