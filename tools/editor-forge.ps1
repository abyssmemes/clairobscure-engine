#requires -Version 7.0
# Build the GRE compiler with the same group semantics as LevelEditor.
param([ValidateRange(1,16)][int]$Jobs=4)
$ErrorActionPreference='Stop'
$build=[IO.Path]::GetFullPath("$PSScriptRoot/../.build")
$src=Join-Path $build 'xrf-tools'
$rev='fdf3e918bf42819250881fe12a6335ae63340d9b'
$rust='1.100.1'
$old=@{}
foreach($key in 'TEMP','TMP','RUSTUP_HOME','CARGO_HOME'){$old[$key]=[Environment]::GetEnvironmentVariable($key)}
$env:TEMP=$env:TMP=[IO.Directory]::CreateDirectory("$build/tmp").FullName
$env:RUSTUP_HOME="$build/rustup"
$env:CARGO_HOME="$build/cargo"
Push-Location $build
try {
    if (!(Test-Path "$src/.git")) {
        git init -q $src
        if ($LASTEXITCODE) {throw 'Cannot initialize Forge checkout'}
        git -C $src remote add origin https://github.com/xray-forge/xrf-tools.git
        if ($LASTEXITCODE) {throw 'Cannot configure Forge remote'}
    }
    Set-Location $src
    git rev-parse --verify --quiet HEAD | Out-Null
    if ($LASTEXITCODE) {
        git fetch --depth=1 origin $rev
        if ($LASTEXITCODE) {throw 'Cannot fetch pinned Forge'}
        git checkout --detach $rev
        if ($LASTEXITCODE) {throw 'Cannot prepare pinned Forge'}
    }
    $file='crates/xrf-editable-level/src/scene/editable_group_tool.rs'
    $impostors='crates/xrf-rawdata/src/level/build/level_build_impostors.rs'
    if ((git rev-parse HEAD) -ne $rev -or (git diff --name-only HEAD -- . ":(exclude)$file" ":(exclude)$impostors")) {
        throw 'Expected the pinned Forge tree without unrelated changes'
    }
    $upstream=(git show "HEAD:$file") -join [char]10
    $begin=$upstream.IndexOf('        for member in Self::get_members(&group)? {')
    $end=$upstream.IndexOf("  ///"+' '+[char]96+'group'+[char]96+"'s members,")
    if ($begin -lt 0 -or $end -le $begin) {throw 'Forge group reader changed'}
    $visit=Get-Content "$PSScriptRoot/forge-group.rs" -Raw -Encoding utf8
    $patch=$upstream.Substring(0,$begin)+$visit.TrimEnd().Replace([string][char]13,'')+[char]10+[char]10+$upstream.Substring($end)
    $current=(Get-Content -LiteralPath $file -Encoding utf8) -join [char]10
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $file),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge group reader'}
    $upstream=(git show "HEAD:$impostors") -join [char]10
    $current=(Get-Content -LiteralPath $impostors -Encoding utf8) -join [char]10
    $patch=$upstream.Replace('let name: String = LevelLodStrip::get_texture_name(reference);',
        'let name: String = match object.lods.as_deref() {
      Some(strip) if strip.starts_with("lod\\lod_") && strip[8..].chars().all(|c| c.is_ascii_alphanumeric() || c == ''_'' || c == ''-'') => strip.to_owned(),
      _ => LevelLodStrip::get_texture_name(reference),
    };'.Replace([string][char]13,''))
    if ($patch -ceq $upstream) {throw 'Forge impostor reader changed'}
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $impostors),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge impostor reader'}
    if (!(Test-Path "$build/rustup/toolchains/$rust-x86_64-pc-windows-msvc/bin/rustc.exe")) {
        rustup toolchain install $rust --profile minimal --no-self-update
        if ($LASTEXITCODE) {throw 'Cannot install pinned Rust toolchain'}
    }
    cargo "+$rust" build --release --locked --no-default-features -p xrf-cli -j $Jobs *> "$build/xrf-build.log"
    if ($LASTEXITCODE) {throw 'Forge build failed. See .build/xrf-build.log'}
    Get-Item 'target/release/xrf-cli.exe'
} finally {
    Pop-Location
    foreach ($key in $old.Keys) {[Environment]::SetEnvironmentVariable($key,$old[$key])}
}
