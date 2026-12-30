# Run from a signed-in Workers Free account. Only publish the lobby Worker.
[CmdletBinding()]
param([switch]$DryRun)

$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    if (!(Test-Path -LiteralPath 'node_modules/.bin/wrangler.cmd')) {
        & npm.cmd ci --no-fund --no-audit
        if ($LASTEXITCODE) { throw 'Could not install lobby tooling.' }
    }
    & npm.cmd test
    if ($LASTEXITCODE) { throw 'Lobby checks failed.' }
    if ($DryRun) {
        & ./node_modules/.bin/wrangler.cmd deploy --dry-run
        if ($LASTEXITCODE) { throw 'Worker dry run failed.' }
        return
    }

    & ./node_modules/.bin/wrangler.cmd deploy | Tee-Object -Variable deployment | Out-Host
    if ($LASTEXITCODE) { throw 'Cloudflare deployment failed. Check your account and Wrangler login.' }
    $match = [regex]::Match(($deployment -join ' '), 'https://(cttr-lobby\.[a-zA-Z0-9-]+\.workers\.dev)\b')
    if (!$match.Success) {
        throw 'No workers.dev address found. Set the public wss:// address in lobby.txt manually.'
    }
    $endpoint = 'wss://' + $match.Groups[1].Value
    $local = Join-Path (Split-Path -Parent $PSScriptRoot) 'local'
    New-Item -ItemType Directory -Force -Path $local | Out-Null
    Set-Content -LiteralPath (Join-Path $local 'lobby.txt') -Value $endpoint -Encoding Ascii
    foreach ($folder in 'CTTR-Windows','desktop-generic','desktop-win') {
        $path = Join-Path $local $folder
        if (Test-Path -LiteralPath (Join-Path $path 'CTTR.exe')) {
            Copy-Item -LiteralPath (Join-Path $local 'lobby.txt') -Destination $path -Force
        }
    }
    Write-Host "Lobby server saved in local/lobby.txt for future packages. Server address is $endpoint"
    Write-Host 'Give all players this file beside CTTR.exe. Existing ZIPs are unchanged.'
} finally {
    Pop-Location
}
