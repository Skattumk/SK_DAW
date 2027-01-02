# SPDX-License-Identifier: AGPL-3.0-only
param([Parameter(Mandatory)][string]$Executable)

$ErrorActionPreference = 'Stop'
$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" |
    Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
if (!$sdk) { throw 'Windows SDK MakeAppx not found' }

$stage = New-Item -ItemType Directory -Path "build/msix-$([guid]::NewGuid())"
try {
    Copy-Item $Executable, "$PSScriptRoot/AppxManifest.xml", LICENSE, assets/fonts/OFL.txt,
        synth/assets/fonts/CaveatBrush-OFL.txt -Destination $stage.FullName

    Add-Type -AssemblyName System.Drawing
    $icon = [System.Drawing.Icon]::ExtractIcon((Resolve-Path $Executable).Path, 0, 256)
    $source = $icon.ToBitmap()
    foreach ($size in 44, 50, 150) {
        $image = [System.Drawing.Bitmap]::new($source, $size, $size)
        $image.Save("$stage/Logo$size.png", [System.Drawing.Imaging.ImageFormat]::Png)
        $image.Dispose()
    }
    $source.Dispose()
    $icon.Dispose()

    & $sdk.FullName pack /d $stage.FullName /p build/SK_DAW.msix /o
    if ($LASTEXITCODE -ne 0) { throw 'MakeAppx failed' }
} finally {
    Remove-Item -LiteralPath $stage.FullName -Recurse -Force
}
