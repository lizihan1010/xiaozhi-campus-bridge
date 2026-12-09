param([ValidateSet('water', 'shower', 'both')][string]$Service = 'both')

$ErrorActionPreference = 'Stop'
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$campusSource = Join-Path $PSScriptRoot '..\chaoxing-integration\CampusLife'

if (-not (Test-Path -LiteralPath $python)) {
    throw 'Python environment missing. Install requirements from README.md first.'
}

function SigningKey([string]$file, [string]$name) {
    if (-not (Test-Path -LiteralPath $file)) {
        throw "CampusLife source missing: $file"
    }
    $match = [regex]::Match((Get-Content -LiteralPath $file -Raw -Encoding UTF8),
                            [regex]::Escape($name) + '\s*=\s*"([^"]+)"')
    if (-not $match.Success) {
        throw "Could not find $name in the local CampusLife source."
    }
    return $match.Groups[1].Value
}

Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Service -in @('water', 'both')) {
        $env:WATER798_LOGIN_SALT = SigningKey (Join-Path $campusSource 'Water798.swift') 'loginSalt'
        try {
            Write-Host 'Water login: enter the SMS and image codes on this computer.'
            & $python water_client.py login
            if ($LASTEXITCODE -ne 0) { throw 'Water login failed; no device was bound.' }
            $device = Read-Host 'Water dispenser number shown in CampusLife'
            & $python water_client.py bind $device
            if ($LASTEXITCODE -ne 0) { throw 'Water device binding failed.' }
            & $python water_client.py status
            if ($LASTEXITCODE -ne 0) { throw 'Water status check failed.' }
        } finally {
            $env:WATER798_LOGIN_SALT = $null
        }
    }
    if ($Service -in @('shower', 'both')) {
        $env:SHOWER_PLATFORM_KEY = SigningKey (Join-Path $campusSource 'ShowerService.swift') 'platformKey'
        try {
            Write-Host 'Shower login: enter your phone and six-digit password on this computer.'
            & $python shower_client.py login
            if ($LASTEXITCODE -ne 0) { throw 'Shower login failed; no device was bound.' }
            & $python shower_client.py bound
            if ($LASTEXITCODE -ne 0) {
                $device = Read-Host 'Shower device number shown in CampusLife'
                & $python shower_client.py bind $device
                if ($LASTEXITCODE -ne 0) { throw 'Shower device binding failed.' }
            } else {
                Write-Host 'Existing shower device binding retained.'
            }
            & $python shower_client.py status
            if ($LASTEXITCODE -ne 0) { throw 'Shower status check failed.' }
        } finally {
            $env:SHOWER_PLATFORM_KEY = $null
        }
    }
} finally {
    Pop-Location
}

