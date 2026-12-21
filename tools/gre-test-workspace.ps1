#requires -Version 7.0
# Native X-Ray checkpoints use the lab mount even with an isolated APPDATA.
# Reproduce the exact test campaign digest. Never enumerate by a filename prefix.
function Remove-GreLabCheckpoints {
    param([ValidateSet('unified','player','blueprints')][string]$Name,[Parameter(Mandatory)][datetime]$Started)
    $build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../.build'))
    $dir = $build
    foreach($part in @('','gre-cop','mfs_userdata','savedgames')){
        if($part){$dir=Join-Path $dir $part}
        if(!(Test-Path -LiteralPath $dir -PathType Container)){return}
        $entry=Get-Item -LiteralPath $dir -Force -ErrorAction Stop
        if($entry.FullName -ne $dir -or ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Unexpected lab directory $dir"
        }
    }
    $project = if($Name -eq 'player'){'GRE Player Lab'}else{'[unnamed project]'}
    $campaigns = switch($Name){
        'unified' {@{gre_cycle=47;gre_registry_scale=61;gre_travel=62;gre_phantoms=63;gre_guides=60;gre_grip=@(56,57)}}
        'player' {@{gre_export_menu=47;gre_registry_scale=61;gre_travel=62;gre_phantoms=63;gre_guides=60;gre_grip=@(56,57)}}
        'blueprints' {@{gre_lab_pair=58;gre_squad_lab=42;gre_air_lab=52}}
    }
    foreach($campaign in $campaigns.Keys){
        $seed="$build/gre-check-$Name/work/.userdata/Godot/app_userdata/$project/$campaign".Replace('\','/')
        $hash=[Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($seed))
        $key=[Convert]::ToHexString($hash).Substring(0,16).ToLowerInvariant()
        foreach($slot in $campaigns[$campaign]){
            foreach($suffix in '0.scop','0.dds','1.scop','1.dds'){
                $file=Join-Path $dir ('gre_{0}_{1}_{2}' -f $key,$slot,$suffix)
                if(!(Test-Path -LiteralPath $file -PathType Leaf)){continue}
                $entry=Get-Item -LiteralPath $file -Force -ErrorAction Stop
                if($entry.FullName -ne $file -or $entry.DirectoryName -ne $dir -or ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)){
                    throw "Unexpected checkpoint path $file"
                }
                if($entry.CreationTimeUtc -ge $Started){Remove-Item -LiteralPath $file -Force -ErrorAction Stop}
            }
        }
    }
}

# Keep one log set per check. Only remove a scratch directory created by this invocation.
function Invoke-GreTestWorkspace {
    param(
        [Parameter(Mandatory)][ValidateSet('player','unified','sdk','xray','engine','native','blueprints','authoring')][string]$Name,
        [Parameter(Mandatory)][scriptblock]$Check
    )
    $build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../.build'))
    $logs = Join-Path $build "gre-check-$Name"
    foreach ($path in $build,$logs) {
        $dir = [IO.Directory]::CreateDirectory($path)
        if ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Unexpected link in GRE test path $path"
        }
    }
    # Isolate SDK editor runs. A crashed writer must not block a new run
    # or give its successor ownership of previously created files.
    $leaf=if ($Name -eq 'sdk') { 'run-'+[guid]::NewGuid().ToString('N').Substring(0,12) } else { 'work' }
    $scratch = Join-Path $logs $leaf
    # Do not use -Force. A running check or an interrupted run owns an existing directory.
    $null = New-Item -ItemType Directory -Path $scratch -ErrorAction Stop
    $started=[datetime]::UtcNow
    $oldTemp,$oldTmp,$oldAppData = $env:TEMP,$env:TMP,$env:APPDATA
    try {
        $env:TEMP = $env:TMP = [IO.Directory]::CreateDirectory((Join-Path $scratch '.temp')).FullName
        $env:APPDATA = [IO.Directory]::CreateDirectory((Join-Path $scratch '.userdata')).FullName
        & $Check $scratch $logs
    } finally {
        $env:TEMP,$env:TMP,$env:APPDATA = $oldTemp,$oldTmp,$oldAppData
        $item = Get-Item -LiteralPath $scratch -Force -ErrorAction Stop
        if ($item.FullName -ne $scratch -or $item.Parent.FullName -ne $logs -or
            ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            ((Get-Item -LiteralPath $logs).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            ((Get-Item -LiteralPath $build).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Unexpected GRE work directory $scratch"
        }
        if (Get-ChildItem -LiteralPath $scratch -Force -Recurse -Attributes ReparsePoint -ErrorAction Stop | Select-Object -First 1) {
            throw "Unexpected link in $scratch"
        }
        Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction Stop
        if($Name -in 'unified','player','blueprints'){Remove-GreLabCheckpoints -Name $Name -Started $started}
    }
}

function Confirm-GreRasterDevice([string]$Log,[bool]$CompatibilityRequested){
    $lines=@(Select-String -LiteralPath $Log -SimpleMatch 'GRE raster: ' | ForEach-Object Line)
    if(!$lines.Count -or $lines[0] -notmatch 'host selected R4 without hardware probe$'){throw "Unexpected renderer selection $lines"}
    $lines=@($lines | Select-Object -Skip 1)
    $expected=if($CompatibilityRequested){4}else{2}
    $state=[int]$CompatibilityRequested
    if($lines.Count -ne $expected -or $lines[0] -notmatch 'native queue device11=0 context11=0$' -or
        $lines[-1] -notmatch "shutdown device11=$state context11=$state$"){
        throw "Unexpected GRE device lifetime $lines"
    }
    if($CompatibilityRequested -and ($lines[1] -notmatch 'compatibility device created$' -or
        $lines[2] -notmatch 'activated layouts=[1-9]\d* materials=[1-9]\d*$')){
        throw "Expected one R4 device and live bindings on first compatibility draw $lines"
    }
    $lines | ForEach-Object {Write-Host $_}
}

function Confirm-GreBaseImages([string]$Log,[string]$Report){
    $rows=@(Select-String -LiteralPath $Log -SimpleMatch 'GRE base DDS: ' | ForEach-Object Line)
    $geometry=@(Select-String -LiteralPath $Log -SimpleMatch 'GRE static geometry: ' | ForEach-Object Line)
    @($geometry)+@($rows) | Set-Content -LiteralPath $Report
    if(!$rows.Count){throw 'No completed native DDS upload'}
    if($geometry.Count -lt $rows.Count){throw 'Base images published without static geometry'}
    foreach($entry in $geometry){
        # Zaton counts and byte sum from the independent full-stream decode in check-db.
        if($entry -notmatch 'vb=36 ib=13 batches=([1-9]\d*) peak=([1-9]\d*) bytes=99363950$' -or
           [int]$Matches[2] -gt 8MB -or [long]$Matches[1]*[long]$Matches[2] -lt 99363950){
            throw "Incomplete or unbounded geometry upload on the CoP fixture $entry"
        }
    }
    foreach($row in $rows){
        if($row -notmatch 'files=([1-9]\d*) uploaded=(\d+) compressed=\d+ skipped=0 errors=0 batches=([1-9]\d*)$' -or
           [int]$Matches[1] -ne [int]$Matches[2] -or [int]$Matches[3] -lt [Math]::Ceiling([int]$Matches[1]/64.0)){
            throw "Incomplete or unbounded DDS upload on the CoP fixture: $row"
        }
    }
}

function Confirm-GreSimulation([string]$Filesystem,[datetime]$Since,[string]$Report){
    $lab=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-cop")
    if([IO.Path]::GetFullPath($Filesystem) -ne "$lab\fsgame.ltx"){return}
    $logs=@(Get-ChildItem -LiteralPath "$lab/mfs_userdata/logs" -Filter 'xray_*.log' -File |
        Where-Object LastWriteTimeUtc -ge $Since |
        Where-Object {Select-String -LiteralPath $_.FullName -SimpleMatch 'GRE raster:' -Quiet})
    if($logs.Count -ne 1){throw "Expected a single recent simulation log, found $($logs.Count)"}
    $rows=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE raster:|GRE targets:|GRE R4 residency|GRE Frame12:|GRE static geometry:|GRE base DDS:' | ForEach-Object Line)
    $rows|Set-Content -LiteralPath $Report
    $selectors=@($rows -match 'GRE raster:')
    $sectors=@($rows -match 'GRE R4 residency simulation sectors=[1-9]\d* visuals=0 vb=0 ib=0 shaders=0 details=0$')
    if($selectors.Count -ne 3 -or $selectors[0] -notmatch 'host selected R4 without hardware probe$' -or
       $selectors[1] -notmatch 'simulation only adapter=0 device11=0 context11=0$' -or
       $selectors[2] -notmatch 'shutdown device11=0 context11=0$' -or $sectors.Count -ne 3 -or
       @($rows -match 'GRE targets: (boot|end) gbuffer=0 shadows=0 post=0 ready=0 generic=0 capture=0$').Count -ne 2 -or
       $rows.Count -ne 8){throw "Unexpected graphics resources in simulation $rows"}
}

# The guide scenario disconnects and reopens the level several times. Every
# group must retire before R4 frees the resources behind its child visuals.
function Confirm-GreParticleRetirement([string]$Filesystem,[datetime]$Since){
    $lab=[IO.Path]::GetFullPath("$PSScriptRoot/../.build/gre-cop")
    if([IO.Path]::GetFullPath($Filesystem) -ne "$lab\fsgame.ltx"){return}
    $logs=@(Get-ChildItem -LiteralPath "$lab/mfs_userdata/logs" -Filter 'xray_*.log' -File |
        Where-Object LastWriteTimeUtc -ge $Since |
        Where-Object {Select-String -LiteralPath $_.FullName -SimpleMatch 'GRE raster:' -Quiet})
    if($logs.Count -ne 1){throw "Expected one GRE session for the particle check"}
    $rows=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE R4 residency simulation sectors=|GRE level particles:' | ForEach-Object Line)
    if($rows.Count -lt 4 -or $rows.Count%2){throw "Unmatched level reloads $rows"}
    for($i=0;$i -lt $rows.Count;$i+=2){
        if($rows[$i] -notmatch 'GRE R4 residency simulation sectors=' -or $rows[$i+1] -notmatch 'GRE level particles: retired=\d+ active=0 queued=0$'){
            throw "Particles survived a level reload $rows"
        }
    }
    $rows -match 'GRE level particles:' | ForEach-Object {Write-Host $_}
}
