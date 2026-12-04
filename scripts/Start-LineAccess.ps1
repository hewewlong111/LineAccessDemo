$ErrorActionPreference = 'Stop'
$project = Split-Path $PSScriptRoot -Parent
$bin = Join-Path $project 'bin'
$data = Join-Path $project 'data'
$serverExe = Join-Path $bin 'access_server.exe'
$clientExe = Join-Path $bin 'access_client.exe'
$port = 45454
$serverProcess = $null
$failed = $false

try {
    if (!(Test-Path -LiteralPath $serverExe -PathType Leaf) -or
        !(Test-Path -LiteralPath $clientExe -PathType Leaf)) {
        throw 'Cannot find the Windows executables in the bin folder.'
    }
    $listeners = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners()
    if ($listeners.Port -contains $port) {
        throw "TCP port $port is already in use. Close the running demo or other listener before retrying."
    }

    New-Item -ItemType Directory -Path $data -Force | Out-Null
    $db = Join-Path $data 'line-access.sqlite'
    $serverLog = Join-Path $data 'server.log'
    $serverProcess = Start-Process -FilePath $serverExe `
        -ArgumentList @('--address', '127.0.0.1', '--port', $port, '--db', ('"{0}"' -f $db)) `
        -WorkingDirectory $data -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $data 'server-out.log') -RedirectStandardError $serverLog

    $ready = $false
    for ($attempt = 0; $attempt -lt 50; $attempt++) {
        if ($serverProcess.HasExited) {
            throw "The server exited during startup. See $serverLog"
        }
        $listeners = [Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners()
        if ($listeners.Port -contains $port) {
            $ready = $true
            break
        }
        Start-Sleep -Milliseconds 100
    }
    if (!$ready) {
        throw "The server did not start listening. See $serverLog"
    }

    Write-Host 'Line Access is running. Close the client to stop the local server.'
    $clientProcess = Start-Process -FilePath $clientExe -WorkingDirectory $bin -PassThru -Wait
    if ($clientProcess.ExitCode -ne 0) {
        throw "Client exited with code $($clientProcess.ExitCode)."
    }
} catch {
    $failed = $true
    Write-Host $_.Exception.Message -ForegroundColor Red
} finally {
    if ($null -ne $serverProcess -and !$serverProcess.HasExited) {
        Stop-Process -InputObject $serverProcess -ErrorAction SilentlyContinue
    }
}

if ($failed) { exit 1 }
