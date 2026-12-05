param([string]$Out, [string]$Mode = "send")

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$proj = "C:\Users\rensi\Desktop\远程传输"
$demo = "$proj\示例\游戏库"

if (-not ("Shot9" -as [type])) {
Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Drawing;
using System.Runtime.InteropServices;
public class Shot9 {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool InvalidateRect(IntPtr h, IntPtr r, bool e);
  [DllImport("user32.dll")] public static extern bool UpdateWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
  public static long Find(uint t) {
    long f = 0;
    EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h, out p);
      if (p==t) { var c=new StringBuilder(256); GetClassName(h,c,256);
        if (c.ToString()=="filexferGuiWnd") { f=h.ToInt64(); return false; } } return true; }, IntPtr.Zero);
    return f;
  }
  public static Bitmap Shot(long hh,int w,int h){
    Bitmap b=new Bitmap(w,h);
    using(Graphics g=Graphics.FromImage(b)){ g.Clear(Color.White); IntPtr d=g.GetHdc(); PrintWindow(new IntPtr(hh),d,0); g.ReleaseHdc(d);}
    return b;
  }
}
"@ -ReferencedAssemblies System.Drawing
}

Get-Process -Name "filexfer-gui","filexfer" -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
Remove-Item "C:\Users\rensi\Downloads\filexfer" -Recurse -Force -ErrorAction SilentlyContinue

if ($Mode -eq "send") {
    $gui = Start-Process -FilePath "$proj\bin\filexfer-gui.exe" -ArgumentList @("--serve","$demo","--port","7801") -PassThru
    Start-Sleep -Milliseconds 1800
    & "$proj\bin\filexfer.exe" pull --host 127.0.0.1 --port 7801 --all --out "$env:TEMP\shotout" 2>&1 | Out-Null
    Start-Sleep -Milliseconds 1200
    $h = [Shot9]::Find([uint32]$gui.Id)
}
else {
    $srv = Start-Process -FilePath "$proj\bin\filexfer.exe" -ArgumentList @("serve","--dir","$demo","--port","7801") -PassThru -WindowStyle Hidden
    Start-Sleep -Milliseconds 1000
    $gui = Start-Process -FilePath "$proj\bin\filexfer-gui.exe" -PassThru
    Start-Sleep -Milliseconds 2000
    $h = [Shot9]::Find([uint32]$gui.Id)
    [void][Shot9]::ShowWindow([IntPtr]$h, 9)
    [void][Shot9]::SetForegroundWindow([IntPtr]$h)
    Start-Sleep -Milliseconds 500
    [void][Shot9]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1002, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 500
    [void][Shot9]::SendMessage([Shot9]::GetDlgItem([IntPtr]$h, 1009), 0x000C, [IntPtr]::Zero, "100.95.140.120:7801")
    Start-Sleep -Milliseconds 300
    [void][Shot9]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1010, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 2500
    [void][Shot9]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1012, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 500
    [void][Shot9]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1016, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 4500
}

[void][Shot9]::ShowWindow([IntPtr]$h, 9)
[void][Shot9]::SetForegroundWindow([IntPtr]$h)
Start-Sleep -Milliseconds 600
[void][Shot9]::InvalidateRect([IntPtr]$h, [IntPtr]::Zero, $false)
[void][Shot9]::UpdateWindow([IntPtr]$h)
Start-Sleep -Milliseconds 700

$bmp = [Shot9]::Shot($h, 1400, 1200)
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"SAVED $Out"

Get-Process -Name "filexfer-gui","filexfer" -ErrorAction SilentlyContinue | Stop-Process -Force
Remove-Item "C:\Users\rensi\Downloads\filexfer" -Recurse -Force -ErrorAction SilentlyContinue
