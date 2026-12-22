# SPDX-License-Identifier: GPL-3.0-only
[CmdletBinding()]
param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$ToolsetVersion = '14.52'
)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$cmake = Get-Command cmake.exe -ErrorAction Stop
function Check-Exit([string]$Stage) {
    if ($LASTEXITCODE -ne 0) { throw "$Stage failed (exit $LASTEXITCODE)" }
}
$build = Join-Path $PSScriptRoot "build-vs2026-$ToolsetVersion"
# Detect a running output executable (including a hidden tray instance).
# Never terminate a process automatically: a hardware write may be in progress.
function Assert-OutputWritable([string]$Path) {
    $fullPath = [System.IO.Path]::GetFullPath($Path)
    if (!(Test-Path -LiteralPath $fullPath -PathType Leaf)) { return }
    $processName = [System.IO.Path]::GetFileNameWithoutExtension($fullPath)
    foreach ($process in @(Get-Process -Name $processName -ErrorAction SilentlyContinue)) {
        $runningPath = $null
        try { $runningPath = $process.Path } catch {}
        if ($runningPath -and ([System.IO.Path]::GetFullPath($runningPath) -ieq $fullPath)) {
            throw "Output EXE is running (PID $($process.Id)): $fullPath. Close the program, including its tray icon (Exit), then rerun build.ps1."
        }
    }
    # Also detect file locks, read-only files or denied write access.
    $stream = $null
    try {
        $stream = [System.IO.File]::Open($fullPath, [System.IO.FileMode]::Open, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
    } catch {
        throw "Cannot open output EXE for writing: $fullPath. Close ZenCore from the tray and check file access/locks. $($_.Exception.Message)"
    } finally {
        if ($null -ne $stream) { $stream.Dispose() }
    }
}
function Assert-BuildOutputsWritable {
    Assert-OutputWritable (Join-Path $build "$Configuration\ZenCore-GUI.exe")
}
Assert-BuildOutputsWritable
& $cmake.Source -S $PSScriptRoot -B $build -G 'Visual Studio 18 2026' -A x64 -T "v145,host=x64,version=$ToolsetVersion"
Check-Exit 'Configure (requires CMake 4.2+, installed MSVC 14.52 and Windows SDK)'
Assert-BuildOutputsWritable
& $cmake.Source --build $build --config $Configuration --parallel
Check-Exit 'Compile'
$gui = Join-Path $build "$Configuration\ZenCore-GUI.exe"
if (!(Test-Path -LiteralPath $gui)) { throw "GUI not found: $gui" }
Write-Host "GUI: $gui"
Write-Host "GUI size: $((Get-Item -LiteralPath $gui).Length) bytes"
