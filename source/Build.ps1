[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$output = Join-Path $project '.build'
$compiler = (Get-Command g++.exe -ErrorAction Stop).Source
$windres = Join-Path (Split-Path -Parent $compiler) 'windres.exe'
if ((& $compiler -dumpmachine) -ne 'x86_64-w64-mingw32' -or !(Test-Path -LiteralPath $windres -PathType Leaf)) {
    throw 'A 64-bit MinGW-w64 toolchain (g++ and windres) is required.'
}
New-Item -Path $output -ItemType Directory -Force | Out-Null

Push-Location -LiteralPath $PSScriptRoot
try {
    foreach ($variant in @(
        @{ Name = 'Beishi_LuAn_PrimaryMath_Lab'; Defines = @() }
    )) {
        $defines = $variant.Defines
        $object = Join-Path $output ($variant.Name + '.res.o')
        $exe = Join-Path $output ($variant.Name + '.exe')
        & $windres @defines -i launcher.rc -O coff -o $object
        if ($LASTEXITCODE -ne 0) { throw "Resource compilation failed for $($variant.Name)." }
        & $compiler @defines -std=c++17 -Os -Wall -Wextra -Werror -municode -mwindows -static -s `
            '-Wl,--nxcompat,--dynamicbase,--high-entropy-va,--no-insert-timestamp' `
            -o $exe launcher.cpp $object -lcomctl32 -lshell32 -lole32 -lshlwapi -ladvapi32 -luuid
        if ($LASTEXITCODE -ne 0) { throw "Build failed for $($variant.Name)." }
        Get-Item -LiteralPath $exe | Select-Object Name, Length
    }
} finally {
    Pop-Location
}
