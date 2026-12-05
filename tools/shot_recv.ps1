$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$proj = "C:\Users\rensi\Desktop\远程传输"
Get-Process -Name "filexfer-gui" -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne 6380 } | Stop-Process -Force
Start-Sleep -Milliseconds 300

$gui = Start-Process -FilePath "$proj\bin\filexfer-gui.exe" -PassThru
Start-Sleep -Milliseconds 1500

if (-not ("Gui2" -as [type])) {
Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Drawing;
using System.Runtime.InteropServices;
public class Gui2 {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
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

$h = [Gui2]::Find([uint32]$gui.Id)
"hwnd=$h"
[void][Gui2]::ShowWindow([IntPtr]$h, 9)
[void][Gui2]::SetForegroundWindow([IntPtr]$h)
Start-Sleep -Milliseconds 500

# 切到接收模式
[void][Gui2]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1002, [IntPtr]::Zero)
Start-Sleep -Milliseconds 500

# 填地址（用 Tailscale IP，看起来更真实）
$edit = [Gui2]::GetDlgItem([IntPtr]$h, 1011)
[void][Gui2]::SendMessage($edit, 0x000C, [IntPtr]::Zero, "100.95.140.120:7801")
Start-Sleep -Milliseconds 300
[void][Gui2]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1012, [IntPtr]::Zero)
Start-Sleep -Milliseconds 2000

# 全选 + 下载
[void][Gui2]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1014, [IntPtr]::Zero)
Start-Sleep -Milliseconds 400
[void][Gui2]::PostMessage([IntPtr]$h, 0x0111, [IntPtr]1019, [IntPtr]::Zero)
Start-Sleep -Milliseconds 3500

$bmp = [Gui2]::Shot($h, 1200, 960)
$bmp.Save("$proj\docs\recv.png", [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"saved recv.png"

Stop-Process -Id $gui.Id -Force -ErrorAction SilentlyContinue
Remove-Item "C:\Users\rensi\Downloads\filexfer" -Recurse -Force -ErrorAction SilentlyContinue
