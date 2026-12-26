# Comprueba que el socket de slides.exe solo lo puede usar su dueño, aunque esté en
# una carpeta pública. Crea un usuario local: solo para la máquina de la CI.
$ErrorActionPreference = 'Stop'
if (-not $env:CI) { throw 'Este script crea un usuario local: solo para la CI' }

$dir = 'C:\Users\Public\cs-prueba'
New-Item -ItemType Directory -Force $dir | Out-Null
$abierto = "$dir\abierto.sock"     # control: un socket sin proteger, al que sí se llega
$propio = "$dir\slides.sock"

# Se ejecuta como cada usuario: "conecta" o el error de cada socket
$cliente = @'
param($salida, $rutas)
$r = foreach ($ruta in $rutas -split ';') {
    $s = [Net.Sockets.Socket]::new('Unix', 'Stream', 'Unspecified')
    try { $s.Connect([Net.Sockets.UnixDomainSocketEndPoint]::new($ruta)); 'conecta' }
    catch { "$($_.Exception.InnerException.SocketErrorCode)" }
    finally { $s.Dispose() }
}
Set-Content $salida $r
'@
Set-Content "$dir\cliente.ps1" $cliente

function Pedir($linea) {
    $s = [Net.Sockets.Socket]::new('Unix', 'Stream', 'Unspecified')
    try {
        $s.Connect([Net.Sockets.UnixDomainSocketEndPoint]::new($propio))
        [void]$s.Send([Text.Encoding]::UTF8.GetBytes("$linea`n"))
        $lector = [IO.StreamReader]::new([Net.Sockets.NetworkStream]::new($s))
        return $lector.ReadLine() | ConvertFrom-Json
    } finally { $s.Dispose() }
}

$escucha = [Net.Sockets.Socket]::new('Unix', 'Stream', 'Unspecified')
$escucha.Bind([Net.Sockets.UnixDomainSocketEndPoint]::new($abierto))
$escucha.Listen(8)
$p = Start-Process ./slides.exe -ArgumentList '--remote-socket', $propio, 'examples/pause.md' -PassThru -NoNewWindow
try {
    for ($i = 0; $i -lt 50 -and -not (Test-Path $propio); $i++) { Start-Sleep -Milliseconds 200 }
    Start-Sleep -Seconds 1

    # El dueño sí. slides.exe valida las rutas por su cuenta, sin el puente
    $st = Pedir 'status'
    if (-not $st.ok) { throw "status: $st" }
    if ((Pedir "open $PWD\README.md").ok) { throw 'abrió un archivo de fuera de la raíz' }
    if (-not (Pedir "open $PWD\examples\cover_end.md").ok) { throw 'no abrió un archivo de la raíz' }

    icacls $propio
    $clave = "Aa1!$([guid]::NewGuid())"
    $segura = ConvertTo-SecureString $clave -AsPlainText -Force
    New-LocalUser -Name 'csprueba' -Password $segura | Out-Null
    $cred = [pscredential]::new("$env:COMPUTERNAME\csprueba", $segura)
    $q = Start-Process pwsh -Credential $cred -WorkingDirectory $dir -PassThru -Wait `
        -ArgumentList '-NoProfile', '-File', "$dir\cliente.ps1", "$dir\otro.txt", "$abierto;$propio"
    $r = @(Get-Content "$dir\otro.txt")
    "Otro usuario: socket abierto = $($r[0]); socket de slides = $($r[1])"
    if ($r[0] -ne 'conecta') { throw 'La prueba no vale: el otro usuario no llega ni al socket sin proteger' }
    if ($r[1] -ne 'AccessDenied') { throw 'Otro usuario puede llegar al socket de slides' }
} finally {
    if (-not $p.HasExited) { $p.Kill() }
    $escucha.Dispose()
    Remove-LocalUser -Name 'csprueba' -ErrorAction SilentlyContinue
}
