$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public class NativeXP {
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,string title);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h,int i);
 [DllImport("user32.dll",EntryPoint="SendMessageW")] public static extern IntPtr Send(IntPtr h,int m,int w,IntPtr l);
 [DllImport("user32.dll",EntryPoint="SendMessageW",CharSet=CharSet.Unicode)] public static extern IntPtr Set(IntPtr h,int m,int w,string l);
 [DllImport("user32.dll",EntryPoint="SendMessageW",CharSet=CharSet.Unicode)] public static extern IntPtr Read(IntPtr h,int m,int w,StringBuilder l);
 [DllImport("user32.dll",EntryPoint="SendMessageW")] public static extern IntPtr Print(IntPtr h,int msg,IntPtr dc,int flags);
 [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h,int x,int y,int w,int height,bool repaint);
}
'@
function Get-ControlText([int]$id) {
    $s=[Text.StringBuilder]::new(65536)
    [void][NativeXP]::Read([NativeXP]::GetDlgItem($hwnd,$id),13,$s.Capacity,$s)
    $s.ToString()
}
function Save-ClientView([string]$path) {
    $page=[int]($path -eq 'reply.png')
    [void][NativeXP]::Send($hwnd,32780,$page,0)
    $src=[IO.Path]::ChangeExtension($path,'bmp')
    if(Test-Path $src){
        $bmp=[Drawing.Bitmap]::new((Join-Path (Get-Location) $src))
        $bmp.Save((Join-Path (Get-Location) $path),[Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
    }
}
$env:APPDATA=(Get-Location).Path
$env:DEEPSEEK_API_KEY=''
$p=Start-Process -FilePath .\dsh-winxp.exe -PassThru -WindowStyle Hidden
$hwnd=[IntPtr]::Zero
try {
    for($i=0;$i -lt 70;$i++){
        $hwnd=[NativeXP]::FindWindowEx(0,$hwnd,'DshWinXP','dsh-winxp  /  0.3.0-preview')
        if($hwnd -ne 0){
            $owner=0
            [void][NativeXP]::GetWindowThreadProcessId($hwnd,[ref]$owner)
            if($owner -eq $p.Id){break}
        }
        Start-Sleep -Milliseconds 100
    }
    if(!$hwnd -or $owner -ne $p.Id){throw "No test window. Exited $($p.HasExited) code $($p.ExitCode)"}
    [void][NativeXP]::MoveWindow($hwnd,30,30,996,720,$true)
    if((Get-ControlText 113) -notmatch 'Flash'){throw 'Model button missing'}
    Save-ClientView 'window.png'
    [void][NativeXP]::Send($hwnd,273,109,0)
    if((Get-ControlText 111) -notmatch 'API Key'){throw 'Empty key accepted'}
    $mode=[NativeXP]::GetDlgItem($hwnd,101)
    [void][NativeXP]::Send($mode,334,4,0)
    [void][NativeXP]::Send($hwnd,273,65637,$mode)
    if((Get-ControlText 107) -notmatch '主机模式'){throw 'Mode switch failed'}
    [void][NativeXP]::Set([NativeXP]::GetDlgItem($hwnd,102),12,0,'0123456789abcdef0123456789abcdef')
    [void][NativeXP]::Set([NativeXP]::GetDlgItem($hwnd,108),12,0,'你好 XP')
    [void][NativeXP]::Send($hwnd,273,109,0)
    for($i=0;$i -lt 200;$i++){
        Start-Sleep -Milliseconds 100
        if((Get-ControlText 111) -match '已完成|已保留'){break}
    }
    $out=Get-ControlText 107
    $out
    if($out -notmatch '测试成功' -or (Get-ControlText 108)){throw 'GUI submission failed'}
    Save-ClientView 'reply.png'
    'GUI PASS'
} finally {
    if($hwnd -and $owner -eq $p.Id){[void][NativeXP]::Send($hwnd,16,0,0)}
    if(!$p.WaitForExit(3000)){$p.Kill()}
}
