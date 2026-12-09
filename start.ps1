param([switch]$Reset)

$ErrorActionPreference = 'Stop'
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$savedEndpoint = Join-Path $PSScriptRoot '.xiaozhi-endpoint.txt'

if (-not (Test-Path -LiteralPath $python)) {
    throw 'Python environment missing. Run: py -m venv .venv; .\.venv\Scripts\python.exe -m pip install -r requirements.txt'
}

if ($Reset -or -not (Test-Path -LiteralPath $savedEndpoint)) {
    $secret = Read-Host 'Paste your XiaoZhi MCP wss endpoint (input hidden)' -AsSecureString
    $endpoint = [System.Net.NetworkCredential]::new('', $secret).Password
    try {
        $uri = [uri]$endpoint
    } catch {
        throw 'Invalid endpoint. Copy the complete wss address from xiaozhi.me.'
    }
    if ($uri.Scheme -ne 'wss' -or $uri.Host -ne 'api.xiaozhi.me' -or -not $uri.Query.Contains('token=')) {
        throw 'Invalid endpoint. Copy the complete wss address from xiaozhi.me.'
    }
    $secret | ConvertFrom-SecureString | Set-Content -LiteralPath $savedEndpoint -Encoding ASCII
}

$secret = Get-Content -LiteralPath $savedEndpoint | ConvertTo-SecureString
$env:XIAOZHI_MCP_ENDPOINT = [System.Net.NetworkCredential]::new('', $secret).Password

try {
    Push-Location -LiteralPath $PSScriptRoot
    Write-Host 'Connecting XiaoZhi tools. Keep this window open; chat in a bound XiaoZhi client.'
    & $python connect.py
} finally {
    $env:XIAOZHI_MCP_ENDPOINT = $null
    Pop-Location
}

