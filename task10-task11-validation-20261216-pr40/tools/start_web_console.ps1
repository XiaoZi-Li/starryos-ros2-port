param(
    [string]$Python = 'E:\anaconda3\python.exe',
    [int]$Port = 8000,
    [string]$BoardHost = '169.254.38.73'
)
$ErrorActionPreference = 'Stop'
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$logDir = Join-Path $dir '..'
$stdout = Join-Path $logDir 'web-console-stdout.log'
$stderr = Join-Path $logDir 'web-console-stderr.log'
$proc = Start-Process -FilePath $Python -ArgumentList @(
    (Join-Path $dir 'web_console.py'),
    '--host', '127.0.0.1',
    '--port', "$Port",
    '--board-host', $BoardHost
) -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr -WindowStyle Hidden
Write-Output "web_console_pid=$($proc.Id)"
Write-Output "url=http://127.0.0.1:$Port"
