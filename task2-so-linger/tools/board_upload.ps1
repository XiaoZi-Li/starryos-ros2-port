param(
    [Parameter(Mandatory = $true)][string]$LocalB64,
    [string]$Port = 'COM5',
    [int]$Baud = 1500000,
    [string]$RemoteName = 'p',
    [string]$Tag = '',
    [string]$LogPath = '',
    [int]$ChunkSize = 512,
    [string]$ExpectedSha256 = ''
)

$ErrorActionPreference = 'Stop'
if (-not $Tag) { $Tag = 'u' + [guid]::NewGuid().ToString('N').Substring(0, 8) }
$remoteDir = "/tmp/$Tag"
$remotePath = "$remoteDir/$RemoteName"
$b64 = [System.IO.File]::ReadAllText($LocalB64, [System.Text.Encoding]::ASCII).Trim()
if ($b64 -notmatch '^[A-Za-z0-9+/=]+$') { throw 'Invalid base64 payload' }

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
    return $text.Replace("`r", '')
}

function Read-Until([int]$timeoutMs, [string]$pattern, [bool]$requirePattern = $true) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $sb = [System.Text.StringBuilder]::new()
    while ($sw.ElapsedMilliseconds -lt $timeoutMs) {
        if ($sp.BytesToRead -gt 0) {
            $buf = [byte[]]::new($sp.BytesToRead)
            $n = $sp.Read($buf, 0, $buf.Length)
            Add-Raw $buf $n
            [void]$sb.Append([System.Text.Encoding]::ASCII.GetString($buf, 0, $n))
        }
        $clean = Convert-Clean $sb.ToString()
        if ($requirePattern) {
            if ($clean -match $pattern) { return $clean }
        } elseif ($sw.ElapsedMilliseconds -ge $timeoutMs) {
            return $clean
        }
        Start-Sleep -Milliseconds 15
    }
    if ($requirePattern) { throw "Timeout waiting for pattern $pattern; tail: $($sb.ToString().Substring([Math]::Max(0, $sb.Length - 300)))" }
    return (Convert-Clean $sb.ToString())
}

function Send-Line([string]$line) {
    for ($i = 0; $i -lt $line.Length; $i++) {
        $sp.Write($line.Substring($i, 1))
        if ((($i + 1) % 24) -eq 0) { Start-Sleep -Milliseconds 2 }
    }
    $sp.Write("`r")
}

function Invoke-Command([string]$line, [int]$timeoutMs = 5000) {
    Send-Line $line
    return Read-Until -timeoutMs $timeoutMs -pattern '~ # ' -requirePattern $true
}

$sp.Open()
try {
    Start-Sleep -Milliseconds 250
    $sp.DiscardInBuffer()
    $sp.Write("`r")
    [void](Read-Until -timeoutMs 1200 -pattern '~ # ' -requirePattern $false)
    $r = Invoke-Command "mkdir -p $remoteDir && echo READY_$Tag"
    if ($r -notmatch "READY_$Tag") { throw "mkdir failed: $r" }

    $chunks = [Math]::Ceiling($b64.Length / $ChunkSize)
    for ($i = 0; $i -lt $chunks; $i++) {
        $start = $i * $ChunkSize
        $len = [Math]::Min($ChunkSize, $b64.Length - $start)
        $part = $b64.Substring($start, $len)
        $name = 'b{0:d4}' -f $i
        $cmd = "echo $part > $remoteDir/$name"
        [void](Invoke-Command $cmd 5000)
        if (($i + 1) % 20 -eq 0 -or $i -eq $chunks - 1) {
            Write-Output "uploaded chunk $($i + 1)/$chunks"
        }
    }

    $decode = "cat $remoteDir/b* | base64 -d | gunzip > $remotePath; chmod +x $remotePath; echo DECODED_$Tag"
    $r = Invoke-Command $decode 12000
    if ($r -notmatch "DECODED_$Tag") { throw "decode failed: $r" }
    $r = Invoke-Command "sha256sum $remotePath" 5000
    $m = [regex]::Match($r, '(?m)^([0-9a-f]{64})\s+' + [regex]::Escape($remotePath) + '\s*$')
    if (-not $m.Success) { throw "Could not parse remote sha256: $r" }
    $remoteHash = $m.Groups[1].Value
    Write-Output "remote_path=$remotePath"
    Write-Output "remote_sha256=$remoteHash"
    if ($ExpectedSha256 -and ($remoteHash -ne $ExpectedSha256.ToLowerInvariant())) {
        throw "Remote sha256 mismatch: expected $ExpectedSha256 got $remoteHash"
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
