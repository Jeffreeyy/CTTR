# Build and install the independent Windows player without starting a game window.
[CmdletBinding(DefaultParameterSetName='Accelerated')]
param(
    [Parameter(ParameterSetName='Accelerated')]
    [string]$Iso = (Join-Path $PSScriptRoot 'ISO/Crash Tag Team Racing (USA).iso'),
    [Parameter(ParameterSetName='Generic', Mandatory)]
    [switch]$Generic,
    [switch]$NoLaunch,
    [ValidateRange(1,64)][int]$Jobs = 8,
    [Parameter(ParameterSetName='Accelerated')]
    [switch]$Verify
)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
$previousPath = $env:Path
$previousCC = $env:CC
$previousCXX = $env:CXX
try {
    if (!$Generic) { $Iso = (Resolve-Path -LiteralPath $Iso -ErrorAction Stop).ProviderPath }
    if ($Verify) {
        $expected = '096F5BF395C18B2A7D0B132CED56A14AD791299A4FF929EC871E81C5DB67AC12'
        if ((Get-FileHash -LiteralPath $Iso -Algorithm SHA256).Hash -ne $expected) {
            throw 'The input differs from the tested US disc.'
        }
    }
    $compiler = "$PSScriptRoot/local/llvm-mingw-20260908-ucrt-x86_64/bin"
    if (!(Test-Path -LiteralPath "$compiler/clang++.exe")) { & ./setup-compiler.ps1 }
    $vs = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake"
    $env:Path = "$compiler;$env:Path;$vs/CMake/bin;$vs/Ninja"
    $env:CC = 'clang'
    $env:CXX = 'clang++'
    Get-Command python, cmake, ninja, clang++ -ErrorAction Stop | Out-Null
    $build = "$PSScriptRoot/local/desktop-win"
    if ($Generic) { $build = "$PSScriptRoot/local/desktop-generic" }
    $options = @('player/package.py', '--build', $build, '--jobs', $Jobs)
    if ($NoLaunch) { $options += '--no-launch' }
    if ($Generic) { $options += '--generic' } else { $options += $Iso }
    $sdl = "$PSScriptRoot/local/desktop-deps/SDL2-2.32.10"
    if (Test-Path -LiteralPath "$sdl/CMakeLists.txt") { $options += @('--sdl', $sdl) }
    if (Test-Path -LiteralPath 'local/shaderc.zip') { $options += @('--shaderc', 'local/shaderc.zip') }
    & python @options
    if ($LASTEXITCODE) { throw 'CTTR packaging failed.' }
    & cmake --build $build --parallel $Jobs
    if ($LASTEXITCODE) { throw 'Test build failed.' }
    $testOptions = @('--test-dir', $build, '--output-on-failure')
    if ($NoLaunch) { $testOptions += @('-E', '^launch$') }
    & ctest @testOptions
    if ($LASTEXITCODE) { throw 'CTTR tests failed.' }
    if ($Generic) {
        Write-Host "Interpreter ZIP ready in $build. The accelerated installation is unchanged."
        return
    }
    & cmake --install $build --prefix "$PSScriptRoot/local/CTTR-Windows"
    if ($LASTEXITCODE) { throw 'CTTR install failed. Check if another instance is running.' }
    Write-Host 'The standalone player is ready. You can use Play CTTR Enhanced.cmd.'
} finally {
    $env:Path = $previousPath
    $env:CC = $previousCC
    $env:CXX = $previousCXX
    Pop-Location
}
