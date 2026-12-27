#requires -Version 7.0
# Where the asset library or a GAMMA installation lies. A folder that was given once is remembered in .build/library-root.txt,
# so the editor finds it without a parameter. CLAIR_LIBRARY in the environment stands over the remembered one.
function Get-ClairLibrary([string]$Given){
    $note="$PSScriptRoot/../.build/library-root.txt"
    $root=if($Given){$Given}elseif($env:CLAIR_LIBRARY){$env:CLAIR_LIBRARY}elseif([IO.File]::Exists($note)){[IO.File]::ReadAllText($note).Trim()}
    if(!$root){throw 'Say once where the asset library is: tools/editor-project.ps1 -GammaProfile <folder>'}
    if(![IO.File]::Exists("$root/Gamma/profiles/G.A.M.M.A/modlist.txt")){throw "This is not an asset library or a GAMMA installation: $root"}
    $root=(Resolve-Path -LiteralPath $root).Path
    if($Given){$null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($note));[IO.File]::WriteAllText($note,$root)}
    $root
}
