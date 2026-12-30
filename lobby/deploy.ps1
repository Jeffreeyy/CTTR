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
        throw 'No workers.dev address found. Check the deployment and set CTTR_LOBBY_URL manually.'
    }
    $endpoint = 'wss://' + $match.Groups[1].Value
    Write-Host 'To use this relay, run the following in PowerShell on each PC before launching CTTR from the same window.'
    Write-Host "`$env:CTTR_LOBBY_URL = '$endpoint'"
} finally {
    Pop-Location
}
