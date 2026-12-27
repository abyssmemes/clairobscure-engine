# Makes pictures along the way or a whole film.
#   pwsh tools/films/run.ps1 stills|draft|film tools/films/world.mjs [-Out film.mp4]
param([Parameter(Mandatory)][ValidateSet('stills','draft','film')][string]$Mode,[Parameter(Mandatory)][string]$Scene,[string]$Out,[int]$Minutes=9,[string]$GammaRoot)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../library-root.ps1"
$GammaRoot=Get-ClairLibrary $GammaRoot
$root=Split-Path (Split-Path $PSScriptRoot); $world="$root\.build\gre-one"; $play="$world\play"; $scripts="$world\gamedata\scripts"
$bin="$root\monolith\_build\_game\bin_dbg"; $log="$play\appdata\logs\xray_$env:USERNAME.log"; $work="$root\.build\film\$Mode"
New-Item -ItemType Directory -Force $work,$scripts | Out-Null
Remove-Item "$work\*.jpg" -ErrorAction SilentlyContinue
$arguments=@("$root\tools\films\plan.mjs",$Mode,$Scene,$work,"$scripts\gre_film_plan.script")
if($Mode -eq 'film'){$arguments+=$Out}
node @arguments; if($LASTEXITCODE){throw 'No plan'}
Copy-Item "$root\sdk\world\scripts\*.script" $scripts -Force
Copy-Item "$root\sdk\world\configs" "$world\gamedata" -Recurse -Force
Copy-Item "$play\axr_options.ltx" "$play\gamedata\configs\axr_options.ltx" -Force
Copy-Item "$root\tools\films\film.script" "$scripts\gre_film_show.script" -Force
Copy-Item "$root\tools\films\army.script" "$scripts\gre_film_army.script" -Force
Copy-Item "$root\tools\films\operator.script" "$scripts\gre_film_operator.script" -Force
$settings=Copy-Item "$play\appdata\user.ltx" "$play\appdata\user.before-film.ltx" -Force -PassThru
$env:PATH="$GammaRoot\Anomaly\bin\;$env:PATH"
$p=Start-Process "$bin\AnomalyDX11.exe" -WorkingDirectory $play -PassThru -ArgumentList ('-film '+$(if($env:GRE_SHOW_UI){''}else{'--gre-clean-frame '})+'-nosplash -nointro -start server(all/single/alife/new) client(localhost)')
$begin=Get-Date; $seen=0
try{
 while(((Get-Date)-$begin).TotalMinutes -lt $Minutes){
  Start-Sleep 2
  if($p.HasExited){'The game has closed'; break}
  if(!(Test-Path $log) -or (Get-Item $log).LastWriteTime -lt $begin){continue}
  $file=[IO.File]::Open($log,'Open','Read','ReadWrite,Delete'); $reader=[IO.StreamReader]::new($file); $text=$reader.ReadToEnd(); $reader.Close()
  if($text){[IO.File]::WriteAllText("$root\.build\film\last.log",$text)}; $lines=@($text -split "`r?`n" -match 'GRE film|SCRIPT ERR|FATAL|stack trace'); $lines | select -Skip $seen; $seen=$lines.Count
  if($text -match 'stack trace:|GRE film: all done'){break}
 }
}finally{
 if(!$p.HasExited){Stop-Process -Id $p.Id -Force; $p.WaitForExit()}
 Remove-Item "$scripts\gre_film_show.script","$scripts\gre_film_army.script","$scripts\gre_film_operator.script","$scripts\gre_film_plan.script" -Force -ErrorAction SilentlyContinue
 Move-Item "$play\appdata\user.before-film.ltx" "$play\appdata\user.ltx" -Force
}
