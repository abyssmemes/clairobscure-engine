#requires -Version 7.0
param([string]$Levels=".build/local-packs/profile/gamedata/levels",[string]$Layout=".build/yanov-packs/gamma-zones.gru",[string]$ArchiveRoot,[string]$ArchiveLayout=".build/yanov/gamma-zones.gru",[switch]$RunPlayer,[string]$Exe)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $options=@{StaticLevel=$Levels;AtlasLayout=$Layout;ArchiveLayout=$ArchiveLayout;ArchiveRoot=$ArchiveRoot;Exe=$Exe}
    & "$PSScriptRoot/check-gre-native.ps1" @options
    if($RunPlayer){& "$PSScriptRoot/check-gre-native.ps1" @options -ExportGeometry}
}finally{Pop-Location}
