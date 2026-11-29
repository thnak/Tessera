<#
.SYNOPSIS
  Chaos torture for live window resize on Windows (issue: black/white artifacts, hang while dragging).
.DESCRIPTION
  Drives the real window with unpredictable input and checks it for artifacts and liveness.
  Modes: mouse (held drags on every edge/corner: crawls, bursts, stops, reversals, oscillation, jumps),
         setpos (SetWindowPos storms incl. tiny<->huge), mixed (both plus maximize/restore, minimize/restore).
  After each burst it captures the client area and flags: pure-black blocks, a right/bottom strip whose
  colour differs from the content next to it, a settled capture that differs from a clean redraw of the same
  size (stale/partial frame), a message pump that does not answer WM_NULL, a dead process, and a window that
  no longer reacts to a size change (frozen). Failing captures and summary.json go to -OutDir.
  The seed is logged; rerun with the same -Seed to repeat the input sequence.
.EXAMPLE
  powershell -File scripts/ci/win_resize_chaos.ps1 -Exe build\notes\Release\notes.exe -Seconds 120 -Mode mixed
#>
param(
  [Parameter(Mandatory)][string]$Exe,
  [string]$ExeArgs = "--seed",
  [string]$WorkDir = "",
  [int]$Seconds = 60,
  [int]$Seed = 0,
  [ValidateSet("mouse","setpos","mixed")][string]$Mode = "mixed",
  [string]$OutDir = "win_resize_chaos_out",
  [double]$MismatchLimit = 0.002,
  [switch]$StrictTransient,   # also fail on transient (mid-drag) findings, which include DWM one-frame lag
  [ValidateSet("screen","printwindow")][string]$Capture = "screen",   # screen = what the user sees (window kept on screen); printwindow = DWM surface
  [string]$TraceFile = ""   # optional: TESSERA_TRACE_WINDOW for the app (window/frame event log)
)
$ErrorActionPreference = "Stop"
if ($Seed -eq 0) { $Seed = (Get-Random -Minimum 1 -Maximum 2000000000) }
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System; using System.Runtime.InteropServices; using System.Drawing; using System.Drawing.Imaging;
public class U {
 [StructLayout(LayoutKind.Sequential)] public struct RECT{public int L,T,R,B;}
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out RECT r);
 [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out RECT r);
 [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h,ref Point p);
 [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,int dx,int dy,uint d,UIntPtr e);
 [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h,uint m,IntPtr w,IntPtr l,uint f,uint t,out IntPtr r);
 [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h,uint m,IntPtr w,IntPtr l);
 [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h,IntPtr a,int x,int y,int w,int ht,uint f);
 [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h,int c);
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
 [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr h);
 [DllImport("user32.dll")] public static extern int SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
 public static bool Alive(IntPtr h,int ms){ IntPtr r; return SendMessageTimeout(h,0,IntPtr.Zero,IntPtr.Zero,2,(uint)ms,out r)!=IntPtr.Zero; }
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f);
 // PrintWindow(PW_RENDERFULLCONTENT) reads the DWM surface, so occlusion (taskbar) and off-screen parts do not matter.
 public static bool UsePrintWindow=false;
 public static Bitmap Grab(IntPtr h){ if(!UsePrintWindow) return GrabScreen(h); return GrabPw(h); }
 public static Bitmap GrabScreen(IntPtr h){ RECT c; GetClientRect(h,out c); Point o=new Point(0,0); ClientToScreen(h,ref o);
   var b=new Bitmap(Math.Max(1,c.R),Math.Max(1,c.B),PixelFormat.Format32bppArgb); using(var g=Graphics.FromImage(b)) g.CopyFromScreen(o.X,o.Y,0,0,b.Size); return b; }
 public static Bitmap GrabPw(IntPtr h){ RECT c,w; GetClientRect(h,out c); GetWindowRect(h,out w); Point o=new Point(0,0); ClientToScreen(h,ref o);
   int ww=Math.Max(1,w.R-w.L), wh=Math.Max(1,w.B-w.T);
   using(var full=new Bitmap(ww,wh,PixelFormat.Format32bppArgb)){ using(var g=Graphics.FromImage(full)){ IntPtr dc=g.GetHdc(); PrintWindow(h,dc,2); g.ReleaseHdc(dc); }
     var b=new Bitmap(Math.Max(1,c.R),Math.Max(1,c.B),PixelFormat.Format32bppArgb); using(var g2=Graphics.FromImage(b)) g2.DrawImage(full,new Rectangle(0,0,b.Width,b.Height),new Rectangle(o.X-w.L,o.Y-w.T,b.Width,b.Height),GraphicsUnit.Pixel); return b; } }
 static byte[] Bytes(Bitmap b,out int stride){ var d=b.LockBits(new Rectangle(0,0,b.Width,b.Height),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb); stride=d.Stride; var a=new byte[d.Stride*b.Height]; Marshal.Copy(d.Scan0,a,0,a.Length); b.UnlockBits(d); return a; }
 // Returns a list of findings for one capture (empty when clean).
 public static string Check(Bitmap b){ int s; var a=Bytes(b,out s); int w=b.Width,h=b.Height; string res="";
   if(w<80||h<80) return "";
   // pure-black 16x16 blocks
   int blocks=0; for(int by=0;by+16<=h;by+=16) for(int bx=0;bx+16<=w;bx+=16){ bool all=true; for(int y=by;y<by+16&&all;y+=3) for(int x=bx;x<bx+16;x+=3){ int i=y*s+x*4; if(a[i]>6||a[i+1]>6||a[i+2]>6){all=false;break;} } if(all) blocks++; }
   if(blocks>0) res+="black-blocks="+blocks+" ";
   if(w<300||h<300) return res;
   // strips: compare the outermost 6 px with the 6 px that start 24 px inside, row by row
   int bad=0,rows=0; for(int y=40;y<h-40;y+=2){ rows++; int e=y*s+(w-3)*4, n=y*s+(w-30)*4; int d=Math.Abs(a[e]-a[n])+Math.Abs(a[e+1]-a[n+1])+Math.Abs(a[e+2]-a[n+2]); if(d>90) bad++; }
   if(rows>0 && bad*100>rows*60) res+="right-strip-differs="+(100*bad/rows)+"% ";
   bad=0; int cols=0; for(int x=40;x<w-40;x+=2){ cols++; int e=(h-3)*s+x*4, n=(h-30)*s+x*4; int d=Math.Abs(a[e]-a[n])+Math.Abs(a[e+1]-a[n+1])+Math.Abs(a[e+2]-a[n+2]); if(d>90) bad++; }
   if(cols>0 && bad*100>cols*60) res+="bottom-strip-differs="+(100*bad/cols)+"% ";
   return res; }
 public static double Diff(Bitmap x,Bitmap y){ if(x.Width!=y.Width||x.Height!=y.Height) return 1.0; int s1,s2; var a=Bytes(x,out s1); var b=Bytes(y,out s2); long n=0,t=0; for(int j=0;j<x.Height;j+=1) for(int i=0;i<x.Width;i+=1){ int p=j*s1+i*4; t++; if(Math.Abs(a[p]-b[p])+Math.Abs(a[p+1]-b[p+1])+Math.Abs(a[p+2]-b[p+2])>48) n++; } return (double)n/t; }
}
"@
[void][U]::SetProcessDPIAware()
[U]::UsePrintWindow = ($Capture -eq "printwindow")
$rnd = New-Object System.Random($Seed)
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$sw = [Diagnostics.Stopwatch]::StartNew()
$events = New-Object System.Collections.ArrayList
function Log($m) { $l = "{0:F1}s {1}" -f $sw.Elapsed.TotalSeconds, $m; Write-Host $l; Add-Content -Path (Join-Path $OutDir "chaos.log") -Value $l }
function Fail($kind, $detail, $bmp) {
  $n = $events.Count + 1; [void]$events.Add([pscustomobject]@{ n = $n; kind = $kind; detail = $detail; t = $sw.Elapsed.TotalSeconds })
  Log "ARTIFACT[$kind] $detail"
  if ($bmp -ne $null -and $n -le 25) { $bmp.Save((Join-Path $OutDir ("fail{0}_{1}.png" -f $n, $kind))) }
}
Set-Content -Path (Join-Path $OutDir "chaos.log") -Value ""
Log "seed=$Seed mode=$Mode seconds=$Seconds exe=$Exe"
$psi = New-Object Diagnostics.ProcessStartInfo; $psi.FileName = $Exe; $psi.Arguments = $ExeArgs; $psi.UseShellExecute = $false
if ($WorkDir) { $psi.WorkingDirectory = $WorkDir }
$p = [Diagnostics.Process]::Start($psi)
Start-Sleep 4; $p.Refresh(); $h = $p.MainWindowHandle
if ($p.HasExited -or $h -eq $null -or [int64]$h -eq 0) { Log "no window (exit code $($p.ExitCode)); pass the app arguments with -ExeArgs"; exit 2 }
$screenW = [U]::GetSystemMetrics(0); $screenH = [U]::GetSystemMetrics(1)
$SWP = 0x0014 # NOZORDER | NOACTIVATE
# Keep the window above other windows so a screen capture never contains someone else's pixels.
[void][U]::SetWindowPos($h, [IntPtr]::new(-1), 0, 0, 0, 0, 0x0003)
function Rect { $r = New-Object U+RECT; [void][U]::GetWindowRect($h, [ref]$r); $r }
function Pause($lo, $hi) { Start-Sleep -Milliseconds ($rnd.Next($lo, $hi + 1)) }
function Place($x, $y, $w, $hh) {
  if ($Capture -eq "screen") { $w = [Math]::Min($w, $screenW - 40); $hh = [Math]::Min($hh, $screenH - 120); $x = [Math]::Max(0, [Math]::Min($x, $screenW - $w)); $y = [Math]::Max(0, [Math]::Min($y, $screenH - 100 - $hh)) }
  [void][U]::SetWindowPos($h, [IntPtr]::Zero, $x, $y, $w, $hh, $SWP) }
function Restore { if ([U]::IsIconic($h) -or [U]::IsZoomed($h)) { [void][U]::ShowWindow($h, 9); Start-Sleep -Milliseconds 300 } }
# Edge/corner start points in the resizable border (hit test verified).
function BorderPoint($edge) {
  $r = Rect; $mx = [int](($r.L + $r.R) / 2); $my = [int](($r.T + $r.B) / 2)
  switch ($edge) {
    0 { @(([int]($r.R - 3)), ([int]($r.B - 3))) } 1 { @(([int]($r.L + 3)), ([int]($r.B - 3))) } 2 { @(([int]($r.R - 3)), ([int]($r.T + 1))) } 3 { @(([int]($r.L + 3)), ([int]($r.T + 1))) }
    4 { @(($r.R - 3), $my) } 5 { @(($r.L + 3), $my) } 6 { @($mx, ($r.B - 3)) } 7 { @($mx, ($r.T + 1)) }
  }
}
$script:midSamples = 0; $script:midArtifacts = 0
# Transient check while the input is still running: what the user sees during the drag.
function Mid($label) {
  if ([U]::IsIconic($h)) { return }
  $script:midSamples++
  $b = [U]::Grab($h); $f = [U]::Check($b)
  if ($f) { $script:midArtifacts++; if ($script:midArtifacts -le 15) { $b.Save((Join-Path $OutDir ("mid{0}.png" -f $script:midArtifacts))) }; Log "TRANSIENT[$label] $f" }
  $b.Dispose()
}
function MouseBurst {
  Restore
  $r = Rect
  if (($r.R - $r.L) -lt 300 -or ($r.B - $r.T) -lt 250) { Place 100 100 (600 + $rnd.Next(0, 500)) (450 + $rnd.Next(0, 300)); Start-Sleep -Milliseconds 400 }
  $edge = $rnd.Next(0, 8); $pt = BorderPoint $edge
  $px = [int]$pt[0]; $py = [int]$pt[1]
  $ht = [int64][U]::SendMessage($h, 0x84, [IntPtr]::Zero, [IntPtr](($py -shl 16) -bor ($px -band 0xFFFF)))
  if ($ht -lt 10 -or $ht -gt 17) { Log "edge $edge hit test $ht (skipped)"; return }
  [void][U]::SetForegroundWindow($h)
  $x = [int]$px; $y = [int]$py
  [void][U]::SetCursorPos($x, $y); Start-Sleep -Milliseconds 40
  [U]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
  $phases = $rnd.Next(4, 14)
  for ($ph = 0; $ph -lt $phases; $ph++) {
    $kind = $rnd.Next(0, 7); $dx = $rnd.Next(-6, 7); $dy = $rnd.Next(-6, 7); $steps = $rnd.Next(5, 60)
    switch ($kind) {
      0 { $lo = 30; $hi = 150 }   # crawl
      1 { $lo = 1;  $hi = 3 }     # burst
      2 { $lo = 1;  $hi = 150 }   # erratic
      3 { Start-Sleep -Milliseconds ($rnd.Next(200, 2000)); continue } # sudden stop / hold
      4 { $lo = 5; $hi = 20; $dx = -$dx; $dy = -$dy }  # reversal
      5 { $lo = 2; $hi = 30; $x = [int]($x + $rnd.Next(-400, 600)); $y = [int]($y + $rnd.Next(-300, 400)); $dx = 0; $dy = 0; $steps = 1 } # jump tiny<->huge
      6 { $lo = 10; $hi = 40; $osc = 1 }
    }
    for ($i = 0; $i -lt $steps; $i++) {
      if ($kind -eq 6) { $x = [int]($x + $dx * [Math]::Sign([Math]::Sin($i / 3.0)) * 3) } else { $x = [int]($x + $dx); $y = [int]($y + $dy) }
      $x = [Math]::Max(0, [Math]::Min($screenW - 1, $x)); $y = [Math]::Max(0, [Math]::Min($screenH - 1, $y))
      [void][U]::SetCursorPos($x, $y); Pause $lo $hi
      if (($i % 9) -eq 4) { Mid "mouse" }
    }
  }
  [U]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
  Start-Sleep -Milliseconds 100
}
function SetPosStorm {
  Restore
  $n = $rnd.Next(10, 80); $x = $rnd.Next(0, 400); $y = $rnd.Next(0, 250); $w = $rnd.Next(300, 1200); $hh = $rnd.Next(200, 800)
  for ($i = 0; $i -lt $n; $i++) {
    switch ($rnd.Next(0, 5)) {
      0 { $w += $rnd.Next(-5, 6); $hh += $rnd.Next(-5, 6) }
      1 { $w = $rnd.Next(120, $screenW); $hh = $rnd.Next(60, $screenH) }       # tiny<->huge jump
      2 { $x += $rnd.Next(-40, 41); $y += $rnd.Next(-40, 41) }
      3 { $w += 40; Place $x $y $w $hh; $w -= 40 }                              # alternate grow/shrink
      4 { $w = [Math]::Max(120, $w + (($i % 2) * 2 - 1) * $rnd.Next(1, 60)) }   # oscillate
    }
    $w = [Math]::Max(120, [Math]::Min($screenW + 200, $w)); $hh = [Math]::Max(60, [Math]::Min($screenH + 200, $hh))
    Place $x $y $w $hh; if ($rnd.Next(0, 3) -ne 0) { Pause 0 3 } else { Pause 5 150 }
    if (($i % 4) -eq 2) { Mid "setpos" }
  }
}
function WmState {
  $k = $rnd.Next(0, 3)
  if ($k -eq 0) { [void][U]::ShowWindow($h, 3); Start-Sleep -Milliseconds ($rnd.Next(100, 700)); [void][U]::ShowWindow($h, 9) }
  elseif ($k -eq 1) { [void][U]::ShowWindow($h, 6); Start-Sleep -Milliseconds ($rnd.Next(100, 700)); [void][U]::ShowWindow($h, 9) }
  else { [void][U]::ShowWindow($h, 3); [void][U]::ShowWindow($h, 9); [void][U]::ShowWindow($h, 3); Pause 0 5; [void][U]::ShowWindow($h, 9) }
  Start-Sleep -Milliseconds 300
}
function KeepOnScreen {
  $r = Rect
  if ($r.L -lt 0 -or $r.T -lt 0 -or $r.R -gt $screenW -or $r.B -gt $screenH) {
    Place 20 20 ([Math]::Min($r.R - $r.L, $screenW - 60)) ([Math]::Min($r.B - $r.T, $screenH - 120)); Start-Sleep -Milliseconds 300
  }
}
function Settle($label) {
  # Checks: pump answers, process alive, no artifacts while settled, a settled frame equals a clean redraw.
  Start-Sleep -Milliseconds 700
  if ($p.HasExited) { Fail "exited" "$label exit code $($p.ExitCode)" $null; return $false }
  if (-not [U]::Alive($h, 3000)) { Fail "pump-hung" "$label WM_NULL timeout" $null; return $false }
  if ([U]::IsIconic($h)) { return $true }
  $a = [U]::Grab($h); $f = [U]::Check($a)
  if ($f) { Fail "artifact" "$label $f" $a }
  $r = Rect; $w = $r.R - $r.L; $hh = $r.B - $r.T
  if (-not [U]::IsZoomed($h) -and $w -gt 200) {
    # Clean redraw at the same size: nudge +30 px (live check) then back.
    Place $r.L $r.T ($w + 30) $hh; Start-Sleep -Milliseconds 400
    $g = [U]::Grab($h); $gf = [U]::Check($g)
    if ($gf) { Fail "artifact-after-grow" "$label $gf" $g }
    if ([U]::Diff($a, $g) -lt 0.0005 -and $a.Width -ne $g.Width) { Fail "frozen" "$label no visible reaction to a size change" $g }
    Place $r.L $r.T $w $hh; Start-Sleep -Milliseconds 400
    $b = [U]::Grab($h)
    $d = if ($a.Width -eq $b.Width -and $a.Height -eq $b.Height) { [U]::Diff($a, $b) } else { 0 }
    if ($d -gt $MismatchLimit) { Fail "stale-vs-clean" ("$label mismatch {0:P2} between settled frame and clean redraw" -f $d) $a; $b.Save((Join-Path $OutDir ("clean{0}.png" -f $events.Count))) }
    $g.Dispose(); $b.Dispose()
  }
  $a.Dispose(); return $true
}
$bursts = 0; $alive = $true
while ($sw.Elapsed.TotalSeconds -lt $Seconds -and $alive) {
  $bursts++
  $kind = switch ($Mode) { "mouse" { "mouse" } "setpos" { "setpos" } default { @("mouse", "mouse", "setpos", "state")[$rnd.Next(0, 4)] } }
  Log "burst $bursts $kind"
  try {
    switch ($kind) { "mouse" { MouseBurst } "setpos" { SetPosStorm } "state" { WmState } }
  } catch { Log "driver error: $_"; [U]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero) }
  # while still mid-sequence: quick sample, then settle
  if (-not [U]::Alive($h, 3000)) { Fail "pump-hung" "burst $bursts ($kind)" $null; $alive = $false; break }
  $alive = Settle "burst $bursts ($kind)"
}
Restore
$summary = [pscustomobject]@{ seed = $Seed; mode = $Mode; seconds = $Seconds; bursts = $bursts; artifacts = $events.Count; midSamples = $script:midSamples; transientArtifacts = $script:midArtifacts; alive = (-not $p.HasExited); events = $events }
$summary | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $OutDir "summary.json")
Log "bursts=$bursts settled-artifacts=$($events.Count) transient-samples=$($script:midSamples) transient-artifacts=$($script:midArtifacts)"
if (-not $p.HasExited) { $p.Kill() }
if ($events.Count -gt 0 -or ($StrictTransient -and $script:midArtifacts -gt 0)) { exit 1 } else { exit 0 }
