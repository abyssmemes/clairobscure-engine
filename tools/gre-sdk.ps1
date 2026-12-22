#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Import','Build','Compile','Check')][string]$Mode,
    [ValidatePattern('^[a-z][a-z0-9_]*$')][string]$Level='zaton',
    [string]$ArchiveRoot,
    [string[]]$Library=@(),
    [ValidateRange(1,16)][int]$Jobs=4,
    [switch]$Lighting,
    [switch]$AI,
    [switch]$RunPlayer
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$Level=$Level.ToLowerInvariant()
if(!$ArchiveRoot){$ArchiveRoot="$root/.build/gre-cop"}
$lab="$root/.build/gre-sdk"
$scene="$lab/rawdata/levels/$Level.level"
$out="$lab/gamedata/levels/$Level"
$xrf="$root/.build/xrf-tools/target/release/xrf-cli.exe"
$gre="$root/.build/gre-source/bin/godot.windows.editor.x86_64.console.exe"
$reader="$root/tools/godot-mcp/gre-sdk-source.gd"
$log="$root/.build/gre-sdk-$Level"
$deps="$lab/source/gamedata"
function Invoke-ForgeStage([string]$Stage,[string[]]$Options){
    & $xrf level @Options *> "$log-$Stage.log"
    if($LASTEXITCODE){throw "SDK $Stage failed. See $log-$Stage.log"}
    Get-Content -LiteralPath "$log-$Stage.log" -Tail 10
}
function Read-GreInputs([string]$Destination,[string]$Stage,[string[]]$Extra=@()){
    $archives=(Resolve-Path -LiteralPath $ArchiveRoot).Path
    & $gre --headless --path "$root/sdk" --log-file "$log-$Stage.log" --script $reader -- $archives $Level $Destination @Extra
    if($LASTEXITCODE){throw "Archive read failed. See $log-$Stage.log"}
}
if($Mode -ne 'Check' -and !(Test-Path -LiteralPath $xrf)){throw 'Run tools/build-xrf.ps1 first'}
switch($Mode){
    Import {
        if((Test-Path -LiteralPath $scene) -or (Test-Path -LiteralPath "$lab/rawdata/levels/$Level") -or (Test-Path -LiteralPath $out)){
            throw "Existing SDK source for $Level. Import never overwrites a scene."
        }
        . "$PSScriptRoot/gre-test-workspace.ps1"
        Invoke-GreTestWorkspace sdk {
            param($scratch,$logs)
            $data="$scratch/gamedata"
            Read-GreInputs $data 'archive'
            Invoke-ForgeStage 'original' @('verify',"$data/levels/$Level")
            $options=@('decompile',"$data/levels/$Level",'--spawn','all','--dest',$scene,'--jobs',$Jobs)
            foreach($dir in $Library){$options+=@('--library',(Resolve-Path -LiteralPath $dir).Path)}
            $null=New-Item -ItemType Directory -Force $deps
            foreach($file in 'gamemtl.xr','shaders_xrlc.xr','shaders.xr'){
                $from="$data/$file"
                if(!(Test-Path -LiteralPath $from)){continue}
                $to="$deps/$file"
                if(Test-Path -LiteralPath $to){
                    if((Get-FileHash -LiteralPath $to).Hash -ne (Get-FileHash -LiteralPath $from).Hash){
                        throw "SDK library mismatch for $file"
                    }
                }else{Copy-Item -LiteralPath $from -Destination $to}
            }
            Invoke-ForgeStage 'decompile' $options
            # Keep the game's graph ID as the compiler's reference. Forge reuses it
            # only if node cells, order, count and links still match after compilation.
            $null=New-Item -ItemType Directory -Path $out
            Copy-Item -LiteralPath "$data/levels/$Level/level.ai" -Destination $out
        }
    }
    Build {
        Invoke-ForgeStage 'build' @('build',$scene,'--dest',$out,'--game-materials',"$deps/gamemtl.xr",'--sdk-impostor-atlas','--force')
        # A forced build owns build_details.dds and may remove an older atlas.
        # Supply both original files after building only for a read-only layer.
        $inputs=@("$out/build.prj")
        if(!(Test-Path -LiteralPath "$out/build.details")){$inputs+="$scene.xrf.json"}
        Read-GreInputs $deps 'textures' $inputs
    }
    Compile {
        $steps=@('geometry')
        if($Lighting){$steps+='light'}
        if(Test-Path -LiteralPath "$out/build.details"){$steps+='details'}
        if($AI){$steps+='ai'}
        Invoke-ForgeStage 'compile' @('compile',$out,'--steps',($steps -join ','),'--gamedata',$deps,'--textures',"$lab/gamedata/textures",'--jobs',$Jobs,'--force')
        Invoke-ForgeStage 'verify' @('verify',$out)
    }
    Check {
        & "$PSScriptRoot/check-gre-authoring.ps1" -SdkLevel $out -EditorOnly:(!$RunPlayer)
        $test=@{StaticLevel=$out;Textures="$deps/textures"}
        & "$PSScriptRoot/check-gre-native.ps1" @test
        if($RunPlayer){& "$PSScriptRoot/check-gre-native.ps1" @test -ExportGeometry}
    }
}
