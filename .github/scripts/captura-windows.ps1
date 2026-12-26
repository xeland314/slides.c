# Abre slides.exe en el escritorio del runner, comprueba la ventana del presentador
# y guarda ventana-principal.png y ventana-presentador.png.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Win {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, IntPtr title);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int hh, uint flags);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
}
'@

$principal = 'CSlidesWinClass'
$presentador = 'CSlidesPresenterClass'

function Buscar($clase) { [Win]::FindWindowW($clase, [IntPtr]::Zero) }

# Espera a que la ventana exista ($abierta) o deje de existir; falla a los 15 s
function Esperar($clase, $abierta) {
    for ($i = 0; $i -lt 75; $i++) {
        $h = Buscar $clase
        if (($h -ne [IntPtr]::Zero) -eq $abierta) { return $h }
        Start-Sleep -Milliseconds 200
    }
    throw "La ventana $clase no llegó al estado esperado (abierta: $abierta)"
}

function Pulsar($h, $tecla) {
    [void][Win]::PostMessageW($h, 0x0100, [IntPtr]$tecla, [IntPtr]::Zero)   # WM_KEYDOWN
    Start-Sleep -Milliseconds 1500
}

function Capturar($h, $archivo) {
    # Encima de todo (HWND_TOPMOST) y dentro de la pantalla del runner (1024x768)
    [void][Win]::SetWindowPos($h, [IntPtr](-1), 0, 0, 1020, 720, 0x0040)
    Start-Sleep -Milliseconds 1500
    $r = New-Object Win+RECT
    [void][Win]::GetWindowRect($h, [ref]$r)
    $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
    $bmp.Save((Join-Path $PWD $archivo), [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose()
    $bmp.Dispose()
}

$p = Start-Process ./slides.exe -ArgumentList 'examples/pause.md' -PassThru -NoNewWindow
$null = $p.Handle   # sin esto, ExitCode queda vacío
try {
    $m = Esperar $principal $true
    Start-Sleep -Seconds 1
    Pulsar $m 0x27                          # flecha derecha: segunda parte
    Capturar $m 'ventana-principal.png'

    Pulsar $m 0x50                          # P abre el presentador
    $v = Esperar $presentador $true
    Pulsar $v 0x27                          # y desde él también se avanza
    Capturar $v 'ventana-presentador.png'

    Pulsar $v 0x1B                          # Esc cierra solo el presentador
    [void](Esperar $presentador $false)
    if ((Buscar $principal) -eq [IntPtr]::Zero) { throw 'Esc cerró también la ventana principal' }

    Pulsar $m 0x50
    Pulsar (Esperar $presentador $true) 0x51   # Q desde el presentador termina el programa
    if (-not $p.WaitForExit(10000)) { throw 'slides.exe no terminó con Q' }
    if ($p.ExitCode -ne 0) { throw "slides.exe terminó con código $($p.ExitCode)" }
} finally {
    if (-not $p.HasExited) { $p.Kill() }
}
