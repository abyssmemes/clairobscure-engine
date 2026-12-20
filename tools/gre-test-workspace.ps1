#requires -Version 7.0
# Keep one log set per check. Only remove a scratch directory created by this invocation.
function Invoke-GreTestWorkspace {
    param(
        [Parameter(Mandatory)][ValidateSet('player','unified','sdk','xray','engine','native')][string]$Name,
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
    $scratch = Join-Path $logs 'work'
    # Do not use -Force. A running check or an interrupted run owns an existing directory.
    $null = New-Item -ItemType Directory -Path $scratch -ErrorAction Stop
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
    }
}
