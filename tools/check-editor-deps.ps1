#requires -Version 7.0
# Inspect the deployed PE files. Keep the two DLL search roots separate:
# the editor and the Play worker deliberately have different xrGame builds.
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$build=[IO.Path]::GetFullPath("$PSScriptRoot/../.build")
$locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$toolset=(Get-Content -Raw "$vs\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt").Trim()
$dir="$vs\VC\Tools\MSVC\$toolset\bin\Hostx64\x64"
$dump=(Get-Item -LiteralPath "$dir\dumpbin.exe").FullName
$roots=@(
    @{Name='Editor'; Path="$build\ix-out\bin\RelWithDebInfo"; Required='GammaRayEditor.exe','xrECore.dll','xrGame.dll','xrSE_Factory.dll'},
    @{Name='Play'; Path="$build\gre-source\bin\GammaXR"; Required='GammaPlayHost.exe','GammaCook.exe','GammaXR.dll','xrRender_R4.dll','xrGame.dll','xrScripts.dll'},
    @{Name='Forge'; Path="$build\xrf-tools\target\release"; Required=@('xrf-cli.exe')}
)
$bad='(?i)godot|gdextension|orchestrator|^(actor|level|particle|shader)editor\.exe$'
$oldPath=$env:PATH
try {
    $env:PATH="$dir;$env:SystemRoot\System32;$env:SystemRoot"
    foreach($root in $roots) {
        $files=@(Get-ChildItem -LiteralPath $root.Path -File | Where-Object {
            $_.Extension -in '.exe','.dll' -and ($root.Name -ne 'Forge' -or $_.Name -in $root.Required)
        })
        foreach($required in $root.Required) {
            if ($required -notin $files.Name) { throw "Missing $required in $($root.Path)" }
        }
        $external=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach($file in $files) {
            if ($file.Name -match $bad) { throw "Foreign SDK executable $file" }
            $pe=& $dump /nologo /headers /dependents $file.FullName
            if ($LASTEXITCODE -or !($pe -match '8664 machine \(x64\)')) { throw "Invalid Windows x64 binary $file" }
            foreach ($line in $pe) {
                if ($line -notmatch '^\s+([^\s\\/]+\.(dll|exe))\s*$') { continue }
                $name=$Matches[1]
                if ($name -match $bad) { throw "$file imports $name" }
                if ($name -notin $files.Name) { $null=$external.Add($name) }
            }
        }
        if (!$external.Contains('kernel32.dll')) { throw "No dependency table for $($root.Name)" }
        $unresolved=@($external | Where-Object {
            $_ -notmatch '^(api|ext)-ms-' -and !(Test-Path -LiteralPath "$env:SystemRoot\System32\$_" -PathType Leaf)
        })
        if ($unresolved.Count) { throw "Missing imports for $($root.Name) - $($unresolved -join ', ')" }
        [pscustomobject]@{Target=$root.Name; Images=$files.Count; External=$external.Count; Unresolved=$unresolved -join ', '}
    }
} finally { $env:PATH=$oldPath }
