param([int]$Pid_, [string]$Out, [int]$W = 1420, [int]$H = 1240)

Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System; using System.Text; using System.Drawing; using System.Runtime.InteropServices;
public class CapTool {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder sb, int n);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool InvalidateRect(IntPtr h, IntPtr r, bool e);
  [DllImport("user32.dll")] public static extern bool UpdateWindow(IntPtr h);
  public static long Find(uint t) {
    long f=0;
    EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h,out p);
      if(p==t){ var c=new StringBuilder(256); GetClassName(h,c,256);
        if(c.ToString()=="filexferGuiWnd"){ f=h.ToInt64(); return false; } } return true; }, IntPtr.Zero);
    return f; }
  public static Bitmap Shot(long hh,int w,int h){
    Bitmap b=new Bitmap(w,h);
    using(Graphics g=Graphics.FromImage(b)){ g.Clear(Color.White); IntPtr d=g.GetHdc(); PrintWindow(new IntPtr(hh),d,0); g.ReleaseHdc(d);}
    return b; }
}
"@ -ReferencedAssemblies System.Drawing

$h = [CapTool]::Find([uint32]$Pid_)
if ($h -eq 0) { "NO_WINDOW"; exit 1 }
[void][CapTool]::ShowWindow([IntPtr]$h, 9)
[void][CapTool]::SetForegroundWindow([IntPtr]$h)
Start-Sleep -Milliseconds 600
[void][CapTool]::InvalidateRect([IntPtr]$h, [IntPtr]::Zero, $false)
[void][CapTool]::UpdateWindow([IntPtr]$h)
Start-Sleep -Milliseconds 500
$bmp = [CapTool]::Shot($h, $W, $H)
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"OK $Out"
