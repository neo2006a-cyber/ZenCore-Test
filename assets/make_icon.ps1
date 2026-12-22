# SPDX-License-Identifier: GPL-3.0-only
# Optional icon regeneration; ImageMagick is not needed to build ZenCore.
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot 'ryzen-logo.webp'
$target = Join-Path $PSScriptRoot 'zencore.ico'
& magick $source -crop '700x700+250+50' +repage -resize '256x256' -define 'icon:auto-resize=256,128,64,48,32,24,16' $target
if ($LASTEXITCODE -ne 0) { throw 'ICO conversion failed' }
