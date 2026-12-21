#requires -Version 7.0
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
. "$PSScriptRoot/gre-test-workspace.ps1"

function Get-GreSectionHash([string]$Path,[uint32]$Section) {
    $inputFile=[IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        while ($inputFile.BaseStream.Position -lt $inputFile.BaseStream.Length) {
            $type=$inputFile.ReadUInt32()
            $size=$inputFile.ReadUInt32()
            if ($size -gt $inputFile.BaseStream.Length-$inputFile.BaseStream.Position) { throw "Invalid chunk in $Path" }
            if ($type -eq $Section) {
                return [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($inputFile.ReadBytes($size)))
            }
            $inputFile.BaseStream.Position+=$size
        }
        throw "Missing section $Section in $Path"
    } finally { $inputFile.Dispose() }
}

# Import into a private directory. Never send the save test to an existing project.
Invoke-GreTestWorkspace sdk {
    param($scratch,$logs)
    $root=Join-Path $scratch 'project'
    $editor=Join-Path $PSScriptRoot 'editor-project.ps1'
    $opts=@{Project=$root; VerifyTabs='levels\zaton\zaton_tree_9.object'; LoadStart=$true}
    $old=$env:GRE_SAVE_CHECK
    try {
        & $editor -Project $root -Import zaton | Out-Host
        $env:GRE_SAVE_CHECK=$root
        $expect=@{}
        foreach($write in $true,$true,$false) {
            $result=& $editor @opts -VerifySave:$write
            $found=@{}
            foreach($line in Get-Content -LiteralPath $result.Log) {
                if ($line -notmatch 'GRE reload (\w+)=(\S+) expected=(\S+)') { continue }
                $key,$value,$next=$Matches[1],$Matches[2],$Matches[3]
                if ($found.ContainsKey($key) -or $value -eq $next) { throw "Invalid edit for $key" }
                $found[$key]=$value
                if ($expect.ContainsKey($key) -and $expect[$key] -cne $value) {
                    throw "Expected $key=$($expect[$key]), got $value after reopening"
                }
                if ($write) { $expect[$key]=$next }
            }
            foreach ($key in 'model','compiler','effect','group','placement','friction','priority') {
                if (!$found.ContainsKey($key)) { throw "Missing $key in pass save=$write" }
            }
            if ((Get-GreSectionHash "$root/gamedata/gamemtl.xr" 0x1003) -cne
                (Get-GreSectionHash "$root/source/gamedata/gamemtl.xr" 0x1003)) { throw 'Material pair data changed' }
            foreach($section in 0,1,3) {
                if ((Get-GreSectionHash "$root/gamedata/shaders.xr" $section) -cne
                    (Get-GreSectionHash "$root/source/gamedata/shaders.xr" $section)) { throw "Shader section $section changed" }
            }
            $found
        }
        foreach ($file in 'particles.xr','shaders_xrlc.xr') {
            if ((Get-Item -LiteralPath "$root/gamedata/$file").Length -eq 0) { throw "Empty $file" }
        }
        if (Get-ChildItem -LiteralPath $root -Filter '*.writing' -File -Recurse) { throw 'Unpublished resource' }
    } finally {
        $env:GRE_SAVE_CHECK=$old
        if (Test-Path -LiteralPath "$root/logs") {
            Get-ChildItem -LiteralPath "$root/logs" -File -Filter 'leveleditor*.log' |
                Sort-Object LastWriteTime -Descending | Select-Object -First 1 |
                Copy-Item -Destination "$logs/native-save.log" -Force
        }
    }
}
