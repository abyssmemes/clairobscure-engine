# Builds the shaders of the picture ahead: the game takes the ready code from GammaPostR4.bytecode.h and needs no compiler.
$ErrorActionPreference = 'Stop'
$home1 = Join-Path $PSScriptRoot '../monolith/src/Layers/xrRenderPC_R4'
$fxc = Get-ChildItem "${env:ProgramFiles(x86)}/Windows Kits/10/bin/*/x64/fxc.exe" | Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
if (!$fxc) { throw 'fxc.exe of the Windows SDK is needed' }
$temp = Join-Path ([IO.Path]::GetTempPath()) 'GammaPostR4.cso'
$all = [Text.StringBuilder]::new()
foreach ($entry in 'fullscreenVS', 'weaponPS', 'autofocusCS', 'contactPS', 'resolvePS', 'lensPrefilterPS', 'bloomPS', 'finishPS') {
    $define = if ($entry -eq 'autofocusCS') { '/DGRE_AUTOFOCUS=1' } else { '/DGRE_POST=1' }
    & $fxc.FullName $define /nologo /O3 /T ($entry.Substring($entry.Length - 2).ToLowerInvariant() + '_5_0') /E $entry /Fo $temp "$home1/GammaPostR4.hlsl"
    if ($LASTEXITCODE) { throw "$entry was not compiled" }
    $bytes = [IO.File]::ReadAllBytes($temp)
    $null = $all.AppendLine("static const unsigned char $entry[] = {")
    for ($i = 0; $i -lt $bytes.Length; $i += 64) { $null = $all.AppendLine(($bytes[$i..[Math]::Min($bytes.Length - 1, $i + 63)] -join ',') + ',') }
    $null = $all.AppendLine('};')
}
[IO.File]::WriteAllText((Join-Path $home1 'GammaPostR4.bytecode.h'), $all.ToString())
Remove-Item -LiteralPath $temp
