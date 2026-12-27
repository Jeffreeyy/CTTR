# Download the same portable UCRT compiler used for the Windows build.
$ErrorActionPreference = 'Stop'
$dir = Join-Path $PSScriptRoot 'local'
$package = 'llvm-mingw-20260908-ucrt-x86_64'
$archive = Join-Path $dir 'compiler-20260908.zip'
$hash = '1bcf74d06b724aeecaa6412ca85f5b26fb1da770e7cdcefa9263c9c5c3ad34b6'
New-Item -ItemType Directory -Force $dir | Out-Null
if (!(Test-Path $archive) -or (Get-FileHash $archive).Hash -ne $hash) {
    curl.exe -fSL "https://github.com/mstorsjo/llvm-mingw/releases/download/20260908/$package.zip" -o $archive
    if ($LASTEXITCODE -or (Get-FileHash $archive).Hash -ne $hash) { throw 'Compiler download failed verification.' }
}
if (!(Test-Path "$dir\$package\bin\clang++.exe")) {
    tar.exe -xf $archive -C $dir
    if ($LASTEXITCODE) { throw 'Compiler extraction failed.' }
}
