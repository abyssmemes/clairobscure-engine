#requires -Version 5.1
# Where the asset library or a GAMMA installation lies. A folder that was given once is remembered in .build/library-root.txt,
# so the editor finds it without a parameter. An installed editor has the library beside itself. CLAIR_LIBRARY in the environment stands over the remembered one.
# These scripts run in the PowerShell of Windows too, which writes UTF-8 only with a mark at the beginning
function Write-GrePlain([string]$Path,$Lines){[IO.File]::WriteAllLines($Path,[string[]]@($Lines),[Text.UTF8Encoding]::new($false))}
function Get-ClairLibrary([string]$Given){
    $note="$PSScriptRoot/../.build/library-root.txt"
    $root=if($Given){$Given}elseif($env:CLAIR_LIBRARY){$env:CLAIR_LIBRARY}elseif([IO.File]::Exists($note)){[IO.File]::ReadAllText($note).Trim()}
        elseif([IO.Directory]::Exists("$PSScriptRoot/../../assets/Gamma")){"$PSScriptRoot/../../assets"}
    if(!$root){throw 'Say once where the asset library is: tools/editor-project.ps1 -GammaProfile <folder>'}
    if(![IO.File]::Exists("$root/Gamma/profiles/G.A.M.M.A/modlist.txt")){throw "This is not an asset library or a GAMMA installation: $root"}
    $root=(Resolve-Path -LiteralPath $root).Path
    if($Given){$null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($note));[IO.File]::WriteAllText($note,$root)}
    $root
}
