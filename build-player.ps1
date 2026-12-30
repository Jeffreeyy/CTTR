# Windows release entry point, shared by local builds and GitHub Actions.
[CmdletBinding(DefaultParameterSetName='Portable')]
param(
    [Parameter(ParameterSetName='Portable')][switch]$Portable,
    [Parameter(ParameterSetName='Generic', Mandatory)][switch]$Generic,
    [Parameter(ParameterSetName='Private')][switch]$Private,
    [Parameter(ParameterSetName='Private')][string]$Iso,
    [Parameter(ParameterSetName='Private')][switch]$Verify,
    [switch]$NoLaunch,
    [ValidateRange(1,64)][int]$Jobs = 8,
    [string]$Source = $PSScriptRoot
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Source).ProviderPath
$tools = Join-Path $PSScriptRoot 'build/tools'
$package = 'llvm-mingw-20260908-ucrt-x86_64'
$compiler = Join-Path $tools $package
$hash = '1bcf74d06b724aeecaa6412ca85f5b26fb1da770e7cdcefa9263c9c5c3ad34b6'
if ($PSCmdlet.ParameterSetName -eq 'Private') {
    if (!$Iso) { $Iso = "$root/ISO/Crash Tag Team Racing (USA).iso" }
    $Iso = (Resolve-Path -LiteralPath $Iso).ProviderPath
    if ($Verify -and (Get-FileHash -LiteralPath $Iso).Hash -ne '096F5BF395C18B2A7D0B132CED56A14AD791299A4FF929EC871E81C5DB67AC12') {
        throw 'The input differs from the tested US disc.'
    }
}
if (!(Test-Path -LiteralPath "$compiler/bin/clang++.exe")) {
    New-Item -ItemType Directory -Force -Path $tools | Out-Null
    $archive = "$tools/$package.zip"
    curl.exe -fsSL --retry 3 "https://github.com/mstorsjo/llvm-mingw/releases/download/20260908/$package.zip" -o $archive
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $archive).Hash -ne $hash) { throw 'Compiler download failed verification.' }
    tar.exe -xf $archive -C $tools
    if ($LASTEXITCODE) { throw 'Compiler extraction failed.' }
    Remove-Item -LiteralPath $archive
}

$previousPath = $env:Path
$previousCC = $env:CC
$previousCXX = $env:CXX
try {
    $vs = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake"
    $env:Path = "$compiler/bin;$env:Path;$vs/CMake/bin;$vs/Ninja"
    $env:CC = 'clang'
    $env:CXX = 'clang++'
    Get-Command python, cmake, ninja, clang++ -ErrorAction Stop | Out-Null
    $options = @("$PSScriptRoot/player/package.py", '--source', $root, '--jobs', $Jobs)
    if ($NoLaunch) { $options += '--no-launch' }
    if ($Iso) { $options += $Iso }
    elseif ($Generic) { $options += '--generic' }
    else { $options += @('--portable', $compiler) }
    if (Test-Path -LiteralPath "$tools/SDL2-2.32.10/CMakeLists.txt") { $options += @('--sdl', "$tools/SDL2-2.32.10") }
    if (Test-Path -LiteralPath "$tools/shaderc.zip") { $options += @('--shaderc', "$tools/shaderc.zip") }
    & python -B @options
    if ($LASTEXITCODE) { throw 'CTTR build, tests or packaging failed.' }
} finally {
    $env:Path = $previousPath
    $env:CC = $previousCC
    $env:CXX = $previousCXX
}
