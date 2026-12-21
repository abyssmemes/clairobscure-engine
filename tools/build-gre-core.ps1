#requires -Version 7.0
param([ValidateRange(1,16)][int]$Jobs=3,[switch]$Rebuild)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $build='.build/gre-core'
    $null=New-Item -ItemType Directory -Force $build
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc"
    if($LASTEXITCODE){throw 'Shader staging failed'}
    . "$PSScriptRoot/ray-query.ps1"
    Build-GammaRayQuery $build
    & "$PSScriptRoot/build-r4-post.ps1" -FrameOnly
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 C++ x64 required to build GRE'}
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    # Reuse MSVC's transitive include manifests. Keep the signature in the
    # same ignored build metadata, never in the source tree or SDK.
    $units='GammaEditorCore','GammaXRayLevel','GammaR4Session','GammaNative12','GammaRender12','GammaDatabase'
    $flags="/nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /I$build /sourceDependencies $build/ /c /Fo$build/"
    $toolset=(Get-Content -Raw "$vs/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt").Trim()
    $compiler="$vs/VC/Tools/MSVC/$toolset/bin/Hostx64/x64/cl.exe"
    $sha=[Security.Cryptography.SHA256]::Create()
    $hashes=@{}
    function Get-CoreDigest([string]$Path){
        if(!$hashes.ContainsKey($Path)){
            $stream=[IO.File]::OpenRead($Path)
            try{$hashes[$Path]=[Convert]::ToBase64String($sha.ComputeHash($stream))}
            finally{$stream.Dispose()}
        }
        return $hashes[$Path]
    }
    $recipe="$flags|$env:CL|$env:_CL_|$env:INCLUDE|$compiler|$(Get-CoreDigest $compiler)|$(Get-CoreDigest $PSCommandPath)"
    function Get-UnitSignature($Data){
        $inputs=[Text.StringBuilder]::new($recipe)
        foreach($file in @($Data.Source)+$Data.Includes){
            if(![IO.File]::Exists($file)){return $null}
            $null=$inputs.Append((Get-CoreDigest $file))
        }
        return [Convert]::ToBase64String($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($inputs.ToString())))
    }
    function Read-CoreInputs($unit){
        $entry=Get-Content -Raw -LiteralPath "$build/$unit.cpp.json" | ConvertFrom-Json
        if(!$entry.Data.Includes -or $entry.Data.Source -ne [IO.Path]::GetFullPath("$PWD/engine/$unit.cpp")){throw "Invalid compiler dependencies for $unit"}
        if($unit -in 'GammaRender12','GammaNative12','GammaDatabase' -and ($entry.Data.Includes -match '[\\/]d3d11[^\\/]*\.h$')){
            throw "Unexpected D3D11 dependency in $unit"
        }
        return $entry
    }
    $pending=@(foreach($unit in $units){
        if(!$Rebuild -and (Test-Path "$build/$unit.obj") -and (Test-Path "$build/$unit.cpp.json")){
            try{
                $entry=Read-CoreInputs $unit
                if($entry.Signature -and $entry.Signature -ceq (Get-UnitSignature $entry.Data)){continue}
            }catch{Write-Verbose "Refreshing $unit dependencies: $_"}
        }
        $unit
    })
    $library="$build/GammaCore.lib"
    $objects=$units | ForEach-Object {"$build/$_.obj"}
    if(!$pending.Count -and (Test-Path $library)){
        $stamp=(Get-Item $library).LastWriteTimeUtc
        if(!($objects | Where-Object {(Get-Item $_).LastWriteTimeUtc -gt $stamp})){
            Write-Host "GammaCore up to date"
            return
        }
    }
    $steps=@("call ""$vc"" >nul")
    if($pending.Count){
        $sources=$pending | ForEach-Object {"engine/$_.cpp"}
        $steps+="cl $flags /MP$Jobs $sources"
    }
    $steps+="lib /nologo /out:$library $objects"
    & $env:ComSpec /d /c ($steps -join ' && ')
    if($LASTEXITCODE){throw 'Gamma Ray native library build failed'}
    foreach($unit in $pending){
        $entry=Read-CoreInputs $unit
        $signature=Get-UnitSignature $entry.Data
        if(!$signature){throw "Missing compiler input for $unit"}
        $entry|Add-Member -Force -NotePropertyName Signature -NotePropertyValue $signature
        $entry|ConvertTo-Json -Depth 12 -Compress|Set-Content -LiteralPath "$build/$unit.cpp.json" -Encoding utf8
    }
}finally{if($sha){$sha.Dispose()};Pop-Location}
