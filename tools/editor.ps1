#requires -Version 7.0
[CmdletBinding()]
param([ValidateRange(1,8)][int]$Jobs=2, [switch]$ConfigureOnly,
      [switch]$WithRuntime,[switch]$Rebuild,
      [ValidateSet('LevelEditor','xrLevelBuilder','Both')][string]$Target='LevelEditor')
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    if ($ConfigureOnly -and ($Rebuild -or $WithRuntime)) { throw 'ConfigureOnly does not compile or link' }
    if ($WithRuntime -and $Target -eq 'xrLevelBuilder') { throw 'WithRuntime requires the editor target' }
    $rev='70897f6a88a0ae4a399f030aa0018f6b99bd3145'
    $src='.build/ix'
    $out='.build/ix-out'
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cm="$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    if(!(Test-Path $cm)){$cm=(Get-Command cmake.exe).Source}
    if(!(Test-Path "$src/.git")){
        git init -q $src
        if($LASTEXITCODE){throw 'Cannot initialize IX-Ray checkout'}
        git -C $src remote add origin https://github.com/ixray-team/ixray-1.6-stcop.git
        if($LASTEXITCODE){throw 'Cannot set IX-Ray origin'}
        git -C $src sparse-checkout init --cone
        git -C $src sparse-checkout set src cmake sdk gamedata rawdata/objects
        if($LASTEXITCODE){throw 'Cannot configure sparse checkout'}
    }
    git -C $src rev-parse --verify --quiet HEAD | Out-Null
    if($LASTEXITCODE){
        git -C $src fetch --filter=blob:none --depth=1 origin $rev
        if($LASTEXITCODE){throw 'IX-Ray fetch failed'}
        git -C $src checkout --detach $rev
        if($LASTEXITCODE){throw 'IX-Ray checkout failed'}
    }
    if((git -C $src rev-parse HEAD) -ne $rev){throw "Use a clean IX-Ray checkout at $rev"}
    if(!(Test-Path "$src/gamedata/configs/system.ltx")){
        git -C $src sparse-checkout add gamedata rawdata/objects
        if($LASTEXITCODE){throw 'Cannot prepare native editor assets'}
    }
    node "$PSScriptRoot/ix-editor.mjs"
    if($LASTEXITCODE){throw 'Cannot apply Gamma Ray SDK editor integration'}
    $targets=@(if($Target -eq 'Both'){'LevelEditor','xrLevelBuilder'}else{$Target})
    $configure=@()
    if(Test-Path "$out/CMakeCache.txt"){
        $sourcePath=(Resolve-Path $src).Path.Replace('\','/')
        $cache=Get-Content "$out/CMakeCache.txt"
        if($cache -notcontains "CMAKE_HOME_DIRECTORY:INTERNAL=$sourcePath"){$configure+='--fresh'}
    }
    # FetchContent keeps its own absolute paths after a workspace move.
    foreach($dep in 'sdl3','luabind','lunasvg','freetype'){
        $sub="$out/_deps/$dep-subbuild"
        $tree="$out/_deps/$dep-src"
        if((Test-Path "$sub/CMakeCache.txt") -and (Test-Path "$tree/CMakeLists.txt")){
            $dir=(Resolve-Path $sub).Path.Replace('\','/')
            if((Get-Content "$sub/CMakeCache.txt") -notcontains "CMAKE_CACHEFILE_DIR:INTERNAL=$dir"){
                $configure+="-DFETCHCONTENT_SOURCE_DIR_$($dep.ToUpperInvariant())=$((Resolve-Path $tree).Path)"
            }
        }
    }
    & $cm @configure -S $src -B $out -G 'Visual Studio 17 2022' -A x64 -DIXRAY_EDITORS=ON -DIXRAY_UTILS=ON -DIXRAY_PROFILER=OFF -DIXRAY_USE_R1=OFF -DIXRAY_USE_R2=OFF *> .build/ix-config.log
    if($LASTEXITCODE){throw 'IX-Ray configuration failed. See .build/ix-config.log'}
    if(!$ConfigureOnly){
        if ($WithRuntime) {
            & "$PSScriptRoot/editor-forge.ps1" -Jobs $Jobs
            & "$PSScriptRoot/build.ps1" -SkipProbe -Jobs $Jobs -Rebuild:$Rebuild
            & "$PSScriptRoot/link-gre-xray.ps1"
        }
        $clean=@(if ($Rebuild) { '--clean-first' })
        & $cm --build $out @clean --target @targets --config RelWithDebInfo -- /m:1 /nr:false "/p:CL_MPCount=$Jobs" /v:minimal *> .build/ix-build.log
        if($LASTEXITCODE){throw 'IX-Ray build failed. See .build/ix-build.log'}
        if ($targets -contains 'LevelEditor') { & "$PSScriptRoot/build-editor-host.ps1" }
        if ($WithRuntime) { & "$PSScriptRoot/check-editor-deps.ps1" }
        foreach($name in $targets){
            $product=if($name -eq 'LevelEditor'){'GammaRayEditor'}else{$name}
            Get-Item "$out/bin/RelWithDebInfo/$product.exe"
        }
    }
} finally { Pop-Location }
