param([string]$Out = "$env:TEMP\ui1.png", [int]$Mode = -1, [switch]$Keep)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$proj = "C:\Users\rensi\Desktop\远程传输"
Get-Process -Name "filexfer-gui" -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 400

$gui = Start-Process -FilePath "$proj\bin\filexfer-gui.exe" -PassThru
Start-Sleep -Milliseconds 2000

if (-not ("UI" -as [type])) {
Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Drawing;
using System.Runtime.InteropServices;
public class UI {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  public static long Find(uint t) {
    long f = 0;
    EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h, out p);
      if (p==t) { var c=new StringBuilder(256); GetClassName(h,c,256);
        if (c.ToString()=="filexferGuiWnd") { f=h.ToInt64(); return false; } } return true; }, IntPtr.Zero);
    return f;
  }
  public static Bitmap Shot(long hh,int w,int h){
    Bitmap b=new Bitmap(w,h);
    using(Graphics g=Graphics.FromImage(b)){ g.Clear(Color.White); IntPtr d=g.GetHdc(); PrintWindow(new IntPtr(hh),d,2); g.ReleaseHdc(d);}
    return b;
  }
}
"@ -ReferencedAssemblies System.Drawing
}

$h = [UI]::Find([uint32]$gui.Id)
if ($h -eq 0) { "WINDOW_NOT_FOUND"; exit 1 }
[void][UI]::ShowWindow([IntPtr]$h, 5)
[void][UI]::SetForegroundWindow([IntPtr]$h)
Start-Sleep -Milliseconds 800

if ($Mode -ge 0) {
    $id = if ($Mode -eq 0) { 1001 } else { 1002 }
    [void][UI]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]$id, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 600
}

$bmp = [UI]::Shot($h, 1360, 1120)
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"SAVED $Out  HWND=$h PID=$($gui.Id)"
if (-not $Keep) { }
"PID=$($gui.Id)"
