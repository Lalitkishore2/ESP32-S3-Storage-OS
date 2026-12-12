[CmdletBinding()]
param([string]$Project, [string]$Environment)
$ErrorActionPreference = 'Stop'
if (-not $Project) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    $dialog.Title = 'Select your trusted PlatformIO project'
    $dialog.Filter = 'PlatformIO project (platformio.ini)|platformio.ini'
    if ($dialog.ShowDialog() -ne 'OK') { return }
    $Project = Split-Path -Parent $dialog.FileName
    $dialog.Dispose()
}
$python = Join-Path $HOME '.platformio\penv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $python)) {
    throw 'Install PlatformIO Core or the PlatformIO extension in VS Code first.'
}
$arguments = @((Join-Path $PSScriptRoot 'scripts\import_project.py'), $Project, '--open')
if ($Environment) { $arguments += @('--env', $Environment) }
& $python @arguments
if ($LASTEXITCODE) { throw 'Build failed. No firmware was uploaded.' }
