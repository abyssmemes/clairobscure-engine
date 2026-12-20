#requires -Version 7.0
# Legacy test outputs only. Preview by default. No arbitrary paths or prefix arguments.
[CmdletBinding(SupportsShouldProcess)]
param([switch]$Apply)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root '.build'
$pattern = '^(?:(gre-player|gre-unified|gamma-sdk|g0-window|sdk-test|cold-gre|world-core|native-r4|blueprints)-[0-9a-f]{8}(-gre| Проверка GRE|-player|-pack)?|addon-check-[0-9a-f]{32}|skin-compare-(old|new)[0-9a-f]{5})$'
foreach ($folder in $root,$build) {
    $item = Get-Item -LiteralPath $folder -Force
    if (!$item.PSIsContainer -or $item.FullName -ne $folder -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unsafe workspace $folder"
    }
}
if ((git -C $root rev-parse --show-toplevel) -ne $root.Replace('\','/') -or $LASTEXITCODE) { throw 'Expected repository root' }
$tracked = @(git -C $root ls-files -- .build)
if ($LASTEXITCODE -or $tracked.Count) { throw 'Expected untracked build directory' }
$active = @(Get-Process | Where-Object { $_.Path -like "$build\*" })
if ($active) { throw "Close running build tools before cleanup: $($active.ProcessName)" }
function Test-GreFiles([string]$Base,[string[]]$Files) {
    foreach ($file in $Files) {
        if (!(Test-Path -LiteralPath (Join-Path $Base $file) -PathType Leaf)) { return $false }
    }
    return $true
}
function Test-GreNames([string]$Base,[string]$Allowed) {
    return !(Get-ChildItem -LiteralPath $Base -Force | Where-Object { $_.Name -notmatch $Allowed } | Select-Object -First 1)
}
function Test-GreOutput([IO.DirectoryInfo]$Dir) {
    $path = $Dir.FullName
    if ($Dir.Parent.FullName -ne $build -or $Dir.Name -notmatch $pattern -or
        $path -ne (Join-Path $build $Dir.Name) -or (Resolve-Path -LiteralPath $path).Path -ne $path -or
        ($Dir.Attributes -band [IO.FileAttributes]::ReparsePoint)) { return $false }
    if (Get-ChildItem -LiteralPath $path -Recurse -Force -Attributes ReparsePoint | Select-Object -First 1) { return $false }
    switch -Regex ($Dir.Name) {
        '^gre-player-[a-f0-9]{8}$' {
            return (Test-GreFiles $path 'source/project.godot','source/player.gd','source/player.tscn','source/export_presets.cfg','import.log') -and
                (Test-GreNames $path '^(\.userdata|release|source|[\w-]+\.log)$') -and
                (Test-GreNames "$path/source" '^(\.godot|addons|branding|author\.tscn|export_presets\.cfg|player\.tscn|project\.godot|(?:player|shared-frame-test|step-test)\.gd(?:\.uid)?|(?:attempt_\w+|\w+-test)\.torch)$') -and
                (Select-String -Quiet -LiteralPath "$path/source/project.godot" -SimpleMatch 'config/name="GRE Player Lab"')
        }
        '^gre-unified-[a-f0-9]{8}$' {
            return (Test-GreFiles $path 'test.gd','import.log','project.godot','addons/gamma_core/r4_world.gd') -and
                (Test-GreNames $path '^(\.godot|addons|import\.log|world-live\.log|project\.godot|(?:step-test|test)\.gd(?:\.uid)?)$') -and
                (Select-String -Quiet -LiteralPath "$path/test.gd" -SimpleMatch 'GammaR4World')
        }
        '^gamma-sdk-[a-f0-9]{8}$' {
            return (Test-GreFiles $path 'README.md','project.godot','addons/gamma_core/plugin.cfg') -and
                (Test-GreNames $path '^(\.godot|addons|ai|branding|examples|native|project\.godot|README\.md)$')
        }
        '^gamma-sdk-[a-f0-9]{8}-gre$' {
            return (Test-GreFiles $path 'Gamma Ray Editor.exe','Engine/_sc_','Engine/Template/project.godot','README.md') -and
                (Test-GreNames $path '^(Engine|Licenses|Gamma Ray Editor\.exe|README\.md)$')
        }
        '^gamma-sdk-[a-f0-9]{8} Проверка GRE$' {
            return (Test-GreFiles $path 'Gamma Ray Editor.exe','Engine/_sc_','Projects/Workspace/project.godot','import.log') -and
                (Test-GreNames $path '^(Engine|Licenses|Projects|Gamma Ray Editor\.exe|README\.md|import\.log|examples\.log)$') -and
                (Test-GreNames "$path/Projects" '^Workspace(-pack)?$') -and
                (Test-GreNames "$path/Projects/Workspace" '^(\.godot|addons|ai|branding|examples|native|project\.godot|README\.md)$')
        }
        '^gamma-sdk-[a-f0-9]{8}-pack$' {
            return (Test-GreFiles $path 'examples/README.md') -and (Test-GreNames $path '^examples$') -and
                (Test-GreNames "$path/examples" '^(atmosphere|patrol|README\.md)$')
        }
        '^sdk-test-[a-f0-9]{8}$' {
            return (Test-GreFiles $path 'project.godot','studio.tscn','addons/gamma_core/plugin.cfg') -and
                (Test-GreNames $path '^(\.godot|addons|ai|branding|native|project\.godot|saved\.tscn|studio\.tscn|storm\.json|storm\.tres|invalid\.json)$')
        }
        '^cold-gre-[a-f0-9]{8}$' {
            return (Test-GreFiles $path '_sc_','Editor.exe','import.log','project/project.godot') -and
                (Test-GreNames $path '^(editor_data|project|_sc_|Editor\.exe|import\.log)$')
        }
        '^world-core-[a-f0-9]{8}$' {
            return (Test-GreFiles $path 'source/test.gd','source/project.godot','import.log') -and
                (Test-GreNames $path '^(import-\d|player|source|\w+\.log)$')
        }
        '^blueprints-[a-f0-9]{8}$' {
            return (Test-GreFiles $path 'project.godot','addons/probe/plugin.cfg','addons/gamma_core/environment_preset.gd','import.log') -and
                (Select-String -Quiet -LiteralPath "$path/addons/probe/plugin.cfg" -SimpleMatch 'name="GRE graph test"') -and
                (Test-GreNames "$path/addons" '^(gamma_core|orchestrator|probe)$') -and
                (Test-GreNames $path '^(\.godot|addons|branding|project\.godot|author\.tscn|[\w-]+\.log|(attempt_\d+_\w+|gamma_outpost|rules)\.torch|(dialogue|graph)\.png(\.import)?)$')
        }
        '^addon-check-[a-f0-9]{32}$' {
            return (Test-GreFiles $path 'project.godot','native/gamma.gdextension','addons/gamma_core/plugin.cfg') -and
                (Select-String -Quiet -LiteralPath "$path/project.godot" -SimpleMatch 'config/name="Gamma-Ray SDK"') -and
                (Test-GreNames "$path/addons" '^(gamma_core|dialogue_manager|limboai|phantom_camera|terrain_3d)$') -and
                (Test-GreNames $path '^(\.godot|addons|branding|native|project\.godot)$')
        }
        '^(native-r4-[a-f0-9]{8}|skin-compare-(old|new)[a-f0-9]{5})$' {
            # Only generated test scenes with the known harness and frame names.
            $frames='alpha[0-3]|glass|level-[0-2]|native(-aim(-off)?|-level|-no-cover|-restored|-shore|-skins-before-restore|-skins-restored|-solid|-weather--?\d+)?|restore|settled|parts-[01]-[01](-[01])?|shared-(behind|moved|r4|replaced)|skin-(behind|hidden|posed|replaced|restored|shared)'
            if((Test-Path -LiteralPath "$path/test-config") -and !(Test-GreNames "$path/test-config" '^(base|system)\.ltx$')){return $false}
            $harness=(Test-GreFiles $path 'shared-frame-test.gd') -or
                ((Test-GreFiles $path 'project.godot') -and ([IO.File]::ReadAllText("$path/project.godot").Trim() -eq 'config_version=5'))
            foreach($script in 'test.gd','trace.gd'){
                if((Test-GreFiles $path $script) -and (Select-String -Quiet -LiteralPath "$path/$script" -SimpleMatch 'GammaR4Geometry3D.new()')){$harness=$true}
            }
            return $harness -and (Test-GreFiles $path 'project.godot','addons/gamma_core/plugin.cfg','import.log') -and
                (Test-GreNames "$path/addons" '^(gamma_core|orchestrator)$') -and
                (Test-GreNames $path ('^(\.godot|addons|project\.godot|[\w-]+\.log|test-config|actor\.scn|(main|empty|nav_region)\.tscn|export_presets\.cfg|(fall|inventory|motion|player|routes|weapon)\.torch|(test|shared-frame-test|trace)\.gd(\.uid)?|('+ $frames +')\.png)$'))
        }
        '^native-r4-[a-f0-9]{8}-player$' {
            return (Test-GreFiles $path 'Native.exe','Native.pck') -and
                (Test-GreNames $path '^(Native\.(exe|pck)|orchestrator\.windows\.64\.release\.dll)$')
        }
        default { return $false }
    }
}
# Keep authored projects and captures outside recognized disposable test runs.
function Get-GreOutputPath([IO.DirectoryInfo]$Dir) {
    if (Test-GreOutput $Dir) { return $Dir.FullName }
    if ($Dir.Parent.FullName -ne $build -or $Dir.LinkType) { return }
    $base = $Dir.FullName
    switch -Regex ($Dir.Name) {
        '^gamma-sdk-[0-9a-f]{8} Проверка GRE$' {
            $child = 'Engine'
            $markers = @('Gamma Ray Editor.exe','import.log','Projects/Workspace/project.godot','Engine/_sc_','Engine/Template/project.godot')
        }
        '^g0-window-[0-9a-f]{8}$' {
            $child = 'godot'
            $markers = @('godot/project.godot','godot/addons/gamma_ray/plugin.gd','worlds/yanov.route')
        }
        '^sdk-test-[0-9a-f]{8}$' {
            $child = 'Редактор GRE'
            $markers = @('Редактор GRE/Gamma Ray Editor.exe','Редактор GRE/import.log','Мой проект/studio.tscn')
        }
        default { return }
    }
    $candidate = Join-Path $base $child
    if (!(Test-Path -LiteralPath $candidate -PathType Container)) { return }
    if ((Get-Item -LiteralPath $candidate -Force).LinkType -or
        (Resolve-Path -LiteralPath $candidate).Path -ne $candidate -or
        (Get-ChildItem -LiteralPath $candidate -Recurse -Force -Attributes ReparsePoint | Select-Object -First 1)) { return }
    if (Test-GreFiles $base $markers) { return $candidate }
}
$before = (Get-Item -LiteralPath $build).PSDrive.Free
$total = 0L
$removed = 0
$targets = foreach ($dir in Get-ChildItem -LiteralPath $build -Directory -Force) {
    if ($dir.Name -notmatch $pattern) { continue }
    $output = Get-GreOutputPath $dir
    if (!$output) { continue }
    $files = @(Get-ChildItem -LiteralPath $output -Recurse -Force -File)
    if ($files.Where({ $_.Name -eq '.git' -or $_.FullName -match '\\\.git\\|\\\.svn\\|\.(sav|scop|blend|psd|sln|vcxproj)$' },'First').Count) { continue }
    $bytes = ($files | Measure-Object -Sum -Property Length).Sum
    $total += $bytes
    Write-Verbose $output
    [pscustomobject]@{Base=$dir.FullName;Path=$output;Bytes=$bytes;Files=$files.Count;Group=($dir.Name -replace '-([0-9a-f]{32}|[0-9a-f]{8}|(old|new)[0-9a-f]{5})$','')}
}
$targets | Group-Object Group | ForEach-Object {
    [pscustomobject]@{Kind=$_.Name;Folders=$_.Count;GiB=[math]::Round(($_.Group | Measure-Object Bytes -Sum).Sum/1GB,2)}
} | Format-Table
Write-Host ("{0} generated folders, {1:N2} GiB logical size." -f @($targets).Count,($total/1GB))
# A failed packaging run can leave a candidate ZIP next to the unpacked test editor.
$packages = foreach ($zip in Get-ChildItem -LiteralPath $build -File -Filter 'gamma-sdk-*-gre.zip') {
    if ($zip.Name -notmatch '^gamma-sdk-[0-9a-f]{8}-gre\.zip$' -or $zip.LinkType -or
        $zip.DirectoryName -ne $build -or !(Test-Path -LiteralPath "$root/out/GRE-win64.zip")) { continue }
    $archive = [IO.Compression.ZipFile]::OpenRead($zip.FullName)
    try {
        if ($archive.GetEntry('Gamma Ray Editor.exe') -and $archive.GetEntry('Engine/_sc_') -and
            $archive.GetEntry('Engine/Template/project.godot') -and
            !$archive.Entries.Where({ $_.FullName -notmatch '^(Engine/|Licenses/|README\.md$|Gamma Ray Editor\.exe$)' },'First').Count) {
            Write-Host "Unpublished test package $($zip.Name)"
            $zip
        }
    } finally { $archive.Dispose() }
}
if (!$Apply) { Write-Host 'Preview only. Use -Apply to clean these generated outputs.'; return }
foreach ($zip in $packages) {
    $current = Get-Item -LiteralPath $zip.FullName
    if ($current.LinkType -or $current.Length -ne $zip.Length -or $current.LastWriteTimeUtc -ne $zip.LastWriteTimeUtc) { throw 'Package changed' }
    if ($PSCmdlet.ShouldProcess($zip.FullName,'Delete obsolete test package')) {
        Remove-Item -LiteralPath $zip.FullName -ErrorAction Stop
    }
}
foreach ($target in $targets) {
    $dir = Get-Item -LiteralPath $target.Path -Force
    if ((Get-GreOutputPath (Get-Item -LiteralPath $target.Base -Force)) -ne $dir.FullName) { throw "Directory changed during inspection: $dir" }
    $current = Get-ChildItem -LiteralPath $dir.FullName -Force -Recurse -File | Measure-Object -Property Length -Sum
    if ($current.Sum -ne $target.Bytes -or $current.Count -ne $target.Files) { throw "Contents changed: $dir" }
    if ($PSCmdlet.ShouldProcess($dir.FullName,'Delete generated GRE test output')) {
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force -ErrorAction Stop
        $removed++
    }
}
$after = (Get-Item -LiteralPath $build).PSDrive.Free
Write-Host ("Removed {0} folders. Free space change {1:N2} GiB." -f $removed,(($after-$before)/1GB))
