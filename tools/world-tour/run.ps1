# Starts the one world. With -Tour it visits every location by itself, takes pictures and writes the frame rate.
#   pwsh tools/world-tour/run.ps1            play
#   pwsh tools/world-tour/run.ps1 -Tour -Spawn <unpacked all.spawn>
param([switch]$Tour,[string]$Spawn,[int]$Minutes=14,[string]$GammaRoot)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/../library-root.ps1"
$GammaRoot=Get-ClairLibrary $GammaRoot
$root=(Resolve-Path "$PSScriptRoot/../..").Path; $world="$root\.build\gre-one"; $play="$world\play"; $scripts="$world\gamedata\scripts"
$log="$play\appdata\logs\xray_$env:USERNAME.log"
New-Item -ItemType Directory -Force $scripts | Out-Null
Copy-Item "$root\sdk\world\scripts\*.script" $scripts -Force
Copy-Item "$root\sdk\world\configs" "$world\gamedata" -Recurse -Force
Copy-Item "$play\axr_options.ltx" "$play\gamedata\configs\axr_options.ltx" -Force
$tests='gre_probe.script','gre_times.script'
$tests | % {Remove-Item "$scripts\$_" -Force -ErrorAction SilentlyContinue}
$env:PATH="$GammaRoot\Anomaly\bin\;$env:PATH"
$start='-nosplash -nointro -start server(all/single/alife/new) client(localhost)'
$game=@{FilePath="$root\monolith\_build\_game\bin_dbg\AnomalyDX11.exe";WorkingDirectory=$play;PassThru=$true}
if(!$Tour){Remove-Item Env:GRE_SAMPLER -ErrorAction SilentlyContinue; Start-Process @game -ArgumentList $start | Out-Null; return}
if(!$Spawn){throw 'The tour needs -Spawn: the folder of the unpacked all.spawn'}
Push-Location $root; node tools/world-tour/stops.mjs $Spawn "$scripts\gre_probe.script" | Out-Null; $code=$LASTEXITCODE; Pop-Location; if($code){throw 'No list of stops'}
Copy-Item "$PSScriptRoot\gre_times.script" $scripts
$shots="$root\.build\world-shots"; New-Item -ItemType Directory -Force $shots | Out-Null
Add-Type -AssemblyName System.Drawing
Add-Type 'using System;using System.Runtime.InteropServices;public class GreShot{public struct R{public int l,t,r,b;}[DllImport("user32.dll")]public static extern bool PrintWindow(IntPtr h,IntPtr d,uint f);[DllImport("user32.dll")]public static extern bool SetProcessDPIAware();[DllImport("user32.dll")]public static extern bool GetClientRect(IntPtr h,out R r);}'
[void][GreShot]::SetProcessDPIAware()
$env:GRE_SAMPLER='10'
$p=Start-Process @game -ArgumentList "--gre-clean-frame $start"
$begin=Get-Date; $seen=0
try{
 while(((Get-Date)-$begin).TotalMinutes -lt $Minutes){
  Start-Sleep 1
  if($p.HasExited){'The game has closed'; break}
  if(!(Test-Path $log) -or (Get-Item $log).LastWriteTime -lt $begin){continue}
  $file=[IO.File]::Open($log,'Open','Read','ReadWrite,Delete'); $reader=[IO.StreamReader]::new($file); $text=$reader.ReadToEnd(); $reader.Close()
  $lines=@($text -split "`r?`n" -match 'GRE probe: (stop=|tour done)')
  foreach($line in $lines | select -Skip $seen){
   $line
   if($line -match 'stop=(\S+)'){
    $name=$Matches[1]; $r=[GreShot+R]::new(); [void][GreShot]::GetClientRect($p.MainWindowHandle,[ref]$r)
    if($r.r -gt 0){$b=[Drawing.Bitmap]::new($r.r,$r.b); $g=[Drawing.Graphics]::FromImage($b); $h=$g.GetHdc(); [void][GreShot]::PrintWindow($p.MainWindowHandle,$h,3); $g.ReleaseHdc($h); $b.Save("$shots\$name.png"); $g.Dispose(); $b.Dispose()}
   }
  }
  $seen=$lines.Count
  if($text -match 'stack trace:'){'The game has crashed, see the log'; break}
  if($text -match 'tour done'){break}
 }
}finally{
 if(!$p.HasExited){Stop-Process -Id $p.Id -Force}
 Start-Sleep 1; $tests | % {Remove-Item "$scripts\$_" -Force -ErrorAction SilentlyContinue}
 Remove-Item Env:GRE_SAMPLER -ErrorAction SilentlyContinue
}
