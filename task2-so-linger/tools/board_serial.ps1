param(
    [string]$Port = 'COM5',
    [int]$Baud = 1500000,
    [string[]]$Commands = @(),
    [string]$LogPath = '',
    [int]$TimeoutMs = 8000,
    [int]$IdleMs = 800
)

$ErrorActionPreference = 'Stop'

$sp = [System.IO.Ports.SerialPort]::new(
    $Port, $Baud,
    [System.IO.Ports.Parity]::None,
    8,
    [System.IO.Ports.StopBits]::One
)
$sp.Handshake = [System.IO.Ports.Handshake]::None
$sp.DtrEnable = $false
$sp.RtsEnable = $false
$sp.ReadTimeout = 100
$sp.WriteTimeout = 2000
$sp.Encoding = [System.Text.Encoding]::ASCII

$raw = [System.IO.MemoryStream]::new()

function Add-Raw([byte[]]$buffer, [int]$count) {
    if ($count -gt 0) { $raw.Write($buffer, 0, $count) }
}

function Convert-Clean([string]$text) {
    $text = [regex]::Replace($text, '\x1b\[[0-9;?]*[A-Za-z]', '')
    $text = $text.Replace("`r", '')
    return $text
}

function Read-Some([int]$timeoutMs, [int]$quietMs, [bool]$waitForPrompt) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $quiet = [System.Diagnostics.Stopwatch]::StartNew()
    $sb = [System.Text.StringBuilder]::new()
    while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
        if ($sp.BytesToRead -gt 0) {
            $buf = [byte[]]::new($sp.BytesToRead)
            $n = $sp.Read($buf, 0, $buf.Length)
            Add-Raw $buf $n
            [void]$sb.Append([System.Text.Encoding]::ASCII.GetString($buf, 0, $n))
            $quiet.Restart()
        }
        $clean = Convert-Clean $sb.ToString()
        if ($waitForPrompt) {
            if ($clean -match '(root@starry[^\r\n]*#|~ # )') { break }
        } elseif ($quiet.ElapsedMilliseconds -ge $quietMs) {
            break
        }
        Start-Sleep -Milliseconds 20
    }
    return $sb.ToString()
}

function Send-Line([string]$line) {
    for ($i = 0; $i -lt $line.Length; $i++) {
        $sp.Write($line.Substring($i, 1))
        if ((($i + 1) % 24) -eq 0) { Start-Sleep -Milliseconds 2 }
    }
    $sp.Write("`r")
}

$sp.Open()
try {
    Start-Sleep -Milliseconds 250
    # Drain any bytes already waiting, then wake the console with CR.
    if ($sp.BytesToRead -gt 0) {
        $preexisting = [byte[]]::new($sp.BytesToRead)
        $n = $sp.Read($preexisting, 0, $preexisting.Length)
        Add-Raw $preexisting $n
        Write-Output '--- preexisting serial buffer ---'
        Write-Output (Convert-Clean ([System.Text.Encoding]::ASCII.GetString($preexisting, 0, $n)))
    }
    $sp.Write("`r")
    $promptText = Read-Some -timeoutMs 2500 -quietMs 600 -waitForPrompt $false
    Write-Output '--- prompt ---'
    Write-Output (Convert-Clean $promptText)

    foreach ($cmd in $Commands) {
        $before = [int]$raw.Length
        Write-Output ">>> $cmd"
        Send-Line $cmd
        [void](Read-Some -timeoutMs $TimeoutMs -quietMs $IdleMs -waitForPrompt $true)
        $all = $raw.ToArray()
        $segment = [System.Text.Encoding]::ASCII.GetString($all, $before, $all.Length - $before)
        Write-Output (Convert-Clean $segment)
    }
} finally {
    if ($sp.IsOpen) { $sp.Close() }
    $sp.Dispose()
    if ($LogPath) {
        $dir = [System.IO.Path]::GetDirectoryName($LogPath)
        if ($dir) { [System.IO.Directory]::CreateDirectory($dir) | Out-Null }
        [System.IO.File]::WriteAllBytes($LogPath, $raw.ToArray())
    }
}
