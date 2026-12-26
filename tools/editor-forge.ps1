#requires -Version 7.0
# Build the GRE compiler with the same group semantics as LevelEditor.
# With its GPU part: the light and the NPC grid are traced by the card where it has ray tracing.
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
    $lights='crates/xrf-level-compiler/src/light/source/light_layers.rs'
    $alpha='crates/xrf-dds/src/file/dds_sdk_alpha_decoder.rs'
    $sectors='crates/xrf-rawdata/src/level/build/level_build_sectors.rs'
    $collector='crates/xrf-level-compiler/src/geometry/collision/geometry_collector.rs'
    $classes='crates/xrf-spawn/src/data/meta/cls_id.rs'
    if ((git rev-parse HEAD) -ne $rev -or (git diff --name-only HEAD -- . ":(exclude)$file" ":(exclude)$impostors" ":(exclude)$lights" ":(exclude)$alpha" ":(exclude)$sectors" ":(exclude)$collector" ":(exclude)$classes")) {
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
    # Shipped levels may have dynamic lamps only. Sky and sun stay required.
    $upstream=(git show "HEAD:$lights") -join [char]10
    $current=(Get-Content -LiteralPath $lights -Encoding utf8) -join [char]10
    $patch=$upstream.Replace('if lights.is_empty() {','if lights.is_empty() && name != "$static" {')
    if ($patch -ceq $upstream) {throw 'Forge light layers changed'}
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $lights),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge light layers'}
    # Mods ship tiny compressed images such as 2 by 2. Their block is stored whole.
    $upstream=(git show "HEAD:$alpha") -join [char]10
    $current=(Get-Content -LiteralPath $alpha -Encoding utf8) -join [char]10
    $begin=$upstream.IndexOf('    if width % Self::BLOCK_SIDE != 0')
    $end=$upstream.IndexOf('    let blocks_wide: u32')
    if ($begin -lt 0 -or $end -le $begin) {throw 'Forge alpha decoder changed'}
    $patch=($upstream.Substring(0,$begin)+$upstream.Substring($end)).
        Replace('width / Self::BLOCK_SIDE;','width.div_ceil(Self::BLOCK_SIDE);').
        Replace('height / Self::BLOCK_SIDE;','height.div_ceil(Self::BLOCK_SIDE);').
        Replace('        image.put_pixel(',"        let (x, y) = (left + texel as u32 % Self::BLOCK_SIDE, top + texel as u32 / Self::BLOCK_SIDE);`n        if x >= width || y >= height {`n          continue;`n        }`n        image.put_pixel(")
    if (!$patch.Contains('width.div_ceil') -or !$patch.Contains('height.div_ceil') -or !$patch.Contains('if x >= width')) {throw 'Forge alpha decoder changed'}
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $alpha),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge alpha decoder'}
    # A decompiled level marks no default sector, and a new object names none. Forge
    # then gives it a sector that does not exist and the game never draws it. The
    # largest sector is the outdoors.
    $upstream=(git show "HEAD:$sectors") -join [char]10
    $current=(Get-Content -LiteralPath $sectors -Encoding utf8) -join [char]10
    $patch=$upstream.Replace("    Self {`n      numbers,`n      items,",@'
    let default: Option<u16> = default.or_else(|| {
      volumes
        .iter()
        .zip(0u16..)
        .filter_map(|(volume, number)| {
          volume.as_ref().map(|(volume, _)| {
            let size: Vector3d = volume.get_size();

            (size.x * size.y * size.z, number)
          })
        })
        .max_by(|(first, _), (second, _)| first.total_cmp(second))
        .map(|(_, number)| number)
    });

    Self {
      numbers,
      items,
'@.Replace([string][char]13,'').TrimEnd())
    if ($patch -ceq $upstream) {throw 'Forge sectors changed'}
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $sectors),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge sectors'}
    # The same vertices, found through a finer grid. Cordon's took minutes.
    $upstream=(git show "HEAD:$collector") -join [char]10
    if ($upstream.IndexOf('.get_filed(cell)') -lt 0) {throw 'Forge vertex collector changed'}
    $current=(Get-Content -LiteralPath $collector -Encoding utf8) -join [char]10
    $patch=(Get-Content "$PSScriptRoot/forge-collector.rs" -Raw -Encoding utf8).Replace([string][char]13,'').TrimEnd()
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $collector),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge vertex collector'}
    # The table knows the sections of Call of Pripyat only. A project has its own people and things,
    # the editor lists them with their classes in the file that XRF_SECTIONS names.
    $upstream=(git show "HEAD:$classes") -join [char]10
    $current=(Get-Content -LiteralPath $classes -Encoding utf8) -join [char]10
    $patch=$upstream.Replace("    SECTION_TO_CLS_ID.get(section_name).cloned().ok_or_else(|| {",@'
    static LISTED: std::sync::OnceLock<Vec<(String, String)>> = std::sync::OnceLock::new();
    let listed: &Vec<(String, String)> = LISTED.get_or_init(|| {
      std::env::var_os("XRF_SECTIONS")
        .and_then(|path| std::fs::read_to_string(path).ok())
        .unwrap_or_default()
        .lines()
        .filter_map(|line| line.split_once(' '))
        .map(|(name, class)| (name.to_owned(), class.trim().to_owned()))
        .collect()
    });

    SECTION_TO_CLS_ID.get(section_name).cloned().or_else(|| {
      let (_, class) = listed.iter().find(|(name, _)| name == section_name)?;

      Self::from_class_name(class).or_else(|| Self::from_class_name(&format!("{class}_S")))
    }).ok_or_else(|| {
'@.Replace([string][char]13,'').TrimEnd())
    if ($patch -ceq $upstream) {throw 'Forge classes changed'}
    if ($current -ceq $upstream) {
        [IO.File]::WriteAllText((Join-Path $src $classes),$patch+[char]10)
    } elseif ($current -cne $patch) {throw 'Local changes to Forge classes'}
    if (!(Test-Path "$build/rustup/toolchains/$rust-x86_64-pc-windows-msvc/bin/rustc.exe")) {
        rustup toolchain install $rust --profile minimal --no-self-update
        if ($LASTEXITCODE) {throw 'Cannot install pinned Rust toolchain'}
    }
    cargo "+$rust" build --release --locked -p xrf-cli -j $Jobs *> "$build/xrf-build.log"
    if ($LASTEXITCODE) {throw 'Forge build failed. See .build/xrf-build.log'}
    Get-Item 'target/release/xrf-cli.exe'
} finally {
    Pop-Location
    foreach ($key in $old.Keys) {[Environment]::SetEnvironmentVariable($key,$old[$key])}
}
