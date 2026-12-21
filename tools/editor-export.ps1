#requires -Version 7.0
param([ValidatePattern('^[a-zA-Z0-9_-]+$')][string]$Level='zaton')
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $exe=Get-Item -LiteralPath '.build/ix-out/bin/RelWithDebInfo/GammaRayEditor.exe'
    $arg='-gamma-verify-ids'
    if(![Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe.FullName)).Contains($arg)){
        throw 'Build the integrated editor with tools/editor.ps1 -Target LevelEditor'
    }
    $part=Get-Item -LiteralPath ".build/gre-sdk/rawdata/levels/$Level/scene_object.part"
    $before=(Get-FileHash -LiteralPath $part.FullName).Hash
    $count=(Select-String -LiteralPath $part.FullName -Pattern '^\s*objects_count\s*=\s*(\d+)' -List).Matches[0].Groups[1].Value
    $process=Start-Process -FilePath $exe.FullName -WorkingDirectory $part.DirectoryName -ArgumentList $arg -WindowStyle Hidden -PassThru
    try {
        if(!$process.WaitForExit(25000)){
            $process.Kill()
            throw 'Editor placement validation timeout'
        }
        if($process.ExitCode -ne 0){ throw "Editor placement check failed ($($process.ExitCode)), see GammaIdentityCheck.h" }
    } finally { $process.Dispose() }
    if((Get-FileHash -LiteralPath $part.FullName).Hash -ne $before){throw 'Scene changed during validation'}
    $result=[ordered]@{level=$Level;placements=[int]$count;scope='CCustomObject';passes=2;transform=$true;rename=$true;customId=$true;streamRestore=$true;copyGetsNewId=$true;inputSha256=$before}
    $result | ConvertTo-Json | Set-Content -LiteralPath .build/ix-export.json -Encoding utf8NoBOM
    $result
} finally { Pop-Location }
