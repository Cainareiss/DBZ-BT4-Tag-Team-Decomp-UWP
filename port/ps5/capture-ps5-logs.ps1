param(
    [Parameter(Mandatory = $true)]
    [string]$Ps5Address,
    [string]$OutputDirectory = $PSScriptRoot
)

$parsedAddress = $null
if (-not [System.Net.IPAddress]::TryParse($Ps5Address, [ref]$parsedAddress) -or
    $parsedAddress.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetwork) {
    throw 'Informe o IPv4 do PS5, por exemplo 192.168.1.50.'
}

$captureDir = Join-Path $OutputDirectory ('BT4-PS5-logs-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $captureDir -Force | Out-Null
$baseUri = "http://${Ps5Address}:10101"

function Save-ApiResult {
    param([string]$Route, [hashtable]$Body, [string]$FileName)
    $target = Join-Path $captureDir $FileName
    try {
        $result = Invoke-RestMethod -Uri ($baseUri + '/api/v1/' + $Route) -Method Post `
            -ContentType 'application/json' -Body ($Body | ConvertTo-Json -Compress) -TimeoutSec 10
        $result | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $target -Encoding UTF8
        Write-Host "Salvo: $target"
    } catch {
        [pscustomobject]@{
            status = 'request_failed'
            route = $Route
            error = $_.Exception.Message
        } | ConvertTo-Json | Set-Content -LiteralPath $target -Encoding UTF8
        Write-Warning "Nao foi possivel ler $Route."
    }
}

Save-ApiResult 'version' @{} 'version.json'
Save-ApiResult 'games/info' @{ title_id = 'PPSA99854' } 'game-info.json'
Save-ApiResult 'debug-log' @{ max_bytes = 131072 } 'debug-before.json'
Save-ApiResult 'kernel-log' @{ max_bytes = 131072 } 'kernel-before.json'

Read-Host 'Abra o jogo no PS5, espere ele fechar e pressione Enter aqui'

Save-ApiResult 'debug-log' @{ max_bytes = 131072 } 'debug-after.json'
Save-ApiResult 'kernel-log' @{ max_bytes = 131072 } 'kernel-after.json'
Write-Host "Logs em: $captureDir"
