param(
    [switch]$Force,
    [string]$DictDir = ""
)

$ErrorActionPreference = "Stop"
if (-not $DictDir) {
    $DictDir = Join-Path (Resolve-Path (Join-Path $PSScriptRoot "..")).Path "dict"
}
New-Item -ItemType Directory -Force -Path $DictDir | Out-Null

$items = @(
    @{
        Name = "CC-CEDICT (CC BY-SA 4.0)"
        Url  = "https://raw.githubusercontent.com/rhcarvalho/cedict/master/cedict_1_0_ts_utf-8_mdbg.txt"
        File = "cedict.txt"
    },
    @{
        Name = "ECDICT (MIT)"
        Url  = "https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv"
        File = "ecdict.csv"
    }
)

foreach ($it in $items) {
    $out = Join-Path $DictDir $it.File
    if ((Test-Path $out) -and -not $Force) {
        Write-Output "[fetch_dict] $($it.File): exists, skip"
        continue
    }
    Write-Output "[fetch_dict] downloading $($it.Name) ..."
    Invoke-WebRequest -Uri $it.Url -OutFile $out -UseBasicParsing
    $mb = [math]::Round((Get-Item $out).Length / 1MB, 2)
    Write-Output "[fetch_dict] $($it.File): $mb MB"
}
