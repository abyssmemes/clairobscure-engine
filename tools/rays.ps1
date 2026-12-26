# Builds the shaders of the rays ahead: the game takes the ready code from GammaRays.bytecode.h and needs no compiler.
$ErrorActionPreference = 'Stop'
$home1 = Join-Path $PSScriptRoot '../monolith/src/Layers/xrRenderPC_R4'
$dxc = Get-ChildItem "${env:ProgramFiles(x86)}/Windows Kits/10/bin/*/x64/dxc.exe" | Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
if (!$dxc) { throw 'dxc.exe of the Windows SDK is needed' }
$temp = Join-Path ([IO.Path]::GetTempPath()) 'GammaRays.fh'
$out = "// Made by tools/rays.ps1 from GammaRays.hlsl`n#pragma once`n"
foreach ($entry in 'sunCS', 'lightCS', 'mirrorCS', 'keepCS', 'smoothCS', 'softCS', 'rememberCS', 'waterCS', 'bendCS') {
    & $dxc.FullName -nologo -T cs_6_5 -E $entry -O3 -Qstrip_debug -Qstrip_reflect -Vn "ray_$entry" -Fh $temp "$home1/GammaRays.hlsl"
    if ($LASTEXITCODE) { throw "$entry was not compiled" }
    $code = (Get-Content -Raw $temp) -replace '(?s)^.*?(?=const unsigned char)', ''
    $out += ($code -replace '\s+', ' ' -replace '(.{1,240}) ', "`$1`n") + "`n"
}
Set-Content -LiteralPath "$home1/GammaRays.bytecode.h" -Encoding ascii -NoNewline -Value $out
Remove-Item -LiteralPath $temp
