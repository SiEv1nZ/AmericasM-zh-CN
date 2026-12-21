param(
    [Parameter(Mandatory = $false)]
    [string]$Tcc = "tcc.exe",
    [Parameter(Mandatory = $false)]
    [string]$Csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe",
    [Parameter(Mandatory = $false)]
    [string]$OutDir = (Join-Path $PSScriptRoot "..\dist\zh-CN")
)

$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..")
$out = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $out | Out-Null

if (-not (Test-Path $Tcc)) {
    $cmd = Get-Command $Tcc -ErrorAction SilentlyContinue
    if (-not $cmd) { throw "TCC not found: $Tcc. Pass the full path to tcc.exe with -Tcc." }
    $Tcc = $cmd.Source
}
if (-not (Test-Path $Csc)) { throw "C# compiler not found: $Csc" }

$dll = Join-Path $out "americasm-zh.dll"
$exe = Join-Path $out "AmericasM-zh.exe"
$src = Join-Path $root "src"
$lang = Join-Path $root "lang\zh-CN.tsv"

& $Tcc -shared -o $dll (Join-Path $src "hook.c") -luser32
if ($LASTEXITCODE -ne 0) { throw "TCC build failed (exit $LASTEXITCODE)" }
$tccDef = [IO.Path]::ChangeExtension($dll, ".def")
if (Test-Path $tccDef) { Remove-Item $tccDef -Force }

& $Csc /nologo /target:winexe /optimize+ /out:$exe (Join-Path $src "launcher.cs")
if ($LASTEXITCODE -ne 0) { throw "csc build failed (exit $LASTEXITCODE)" }

Copy-Item $lang (Join-Path $out "zh-CN.tsv") -Force
Write-Host "Build complete: $out"
Get-ChildItem $out | Select-Object Name, Length | Format-Table -AutoSize
