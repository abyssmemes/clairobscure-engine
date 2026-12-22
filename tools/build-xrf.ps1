#requires -Version 7.0
[CmdletBinding()]
param([ValidateRange(1,16)][int]$Jobs=4)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build'
$src=Join-Path $build 'xrf-tools'
$rev='fdf3e918bf42819250881fe12a6335ae63340d9b'
$rust='1.100.1'
$old=@{}
foreach($key in 'TEMP','TMP','RUSTUP_HOME','CARGO_HOME'){$old[$key]=[Environment]::GetEnvironmentVariable($key)}
Push-Location $root
try {
    $null=New-Item -ItemType Directory -Force "$build/tmp"
    $env:TEMP=$env:TMP="$build/tmp"
    $env:RUSTUP_HOME="$build/rustup"
    $env:CARGO_HOME="$build/cargo"
    if(!(Test-Path "$src/.git")){
        git init -q $src
        if($LASTEXITCODE){throw 'Cannot initialize X-Ray Forge checkout'}
        git -C $src remote add origin https://github.com/xray-forge/xrf-tools.git
        if($LASTEXITCODE){throw 'Cannot set X-Ray Forge origin'}
    }
    git -C $src rev-parse --verify --quiet HEAD | Out-Null
    if($LASTEXITCODE){
        git -C $src fetch --depth=1 origin $rev
        if($LASTEXITCODE){throw 'X-Ray Forge fetch failed'}
        git -C $src checkout --detach $rev
        if($LASTEXITCODE){throw 'X-Ray Forge checkout failed'}
    }
    if((git -C $src rev-parse HEAD) -ne $rev -or (git -C $src status --porcelain --untracked-files=no)){
        throw "Expected clean X-Ray Forge at $rev"
    }
    rustup toolchain install $rust --profile minimal --no-self-update
    if($LASTEXITCODE){throw "Cannot install Rust $rust"}
    Set-Location $src
    cargo "+$rust" build -p xrf-cli --release --locked --no-default-features -j $Jobs *> "$build/xrf-build.log"
    if($LASTEXITCODE){throw 'X-Ray Forge build failed. See .build/xrf-build.log'}
    Get-Item 'target/release/xrf-cli.exe'
} finally {
    Pop-Location
    foreach($key in $old.Keys){[Environment]::SetEnvironmentVariable($key,$old[$key])}
}
