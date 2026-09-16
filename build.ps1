param(
    [switch]$Test,
    [ValidatePattern('^[a-zA-Z0-9_-]+\.exe$')]
    [string]$OutputName = 'graphics_lab.exe'
)

$ErrorActionPreference = 'Stop'

$taskCompiler = Get-Command g++ -ErrorAction Stop
$taskBuildDir = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $taskBuildDir | Out-Null

& $taskCompiler.Source -std=c++17 -Wall -Wextra -Wpedantic -g -finput-charset=UTF-8 -fexec-charset=UTF-8 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 `
    -I (Join-Path $PSScriptRoot 'include') `
    (Join-Path $PSScriptRoot 'src\main.cpp') `
    (Join-Path $PSScriptRoot 'src\rasterize_line.cpp') `
    (Join-Path $PSScriptRoot 'src\rasterize_arc.cpp') `
    (Join-Path $PSScriptRoot 'src\arc_tool.cpp') `
    (Join-Path $PSScriptRoot 'src\canvas.cpp') `
    (Join-Path $PSScriptRoot 'src\win32_window.cpp') `
    -luser32 -lgdi32 `
    -o (Join-Path $taskBuildDir $OutputName)

if ($LASTEXITCODE -ne 0) {
    throw "C++ build failed with exit code $LASTEXITCODE."
}

Write-Host "Built: $taskBuildDir\$OutputName"

if ($Test) {
    foreach ($taskTestName in @('rasterize_line_test', 'canvas_test', 'line_tool_test', 'rasterize_arc_test')) {
        & $taskCompiler.Source -std=c++17 -Wall -Wextra -Wpedantic -g -finput-charset=UTF-8 -fexec-charset=UTF-8 `
            -I (Join-Path $PSScriptRoot 'include') `
            (Join-Path $PSScriptRoot "tests\$taskTestName.cpp") `
            (Join-Path $PSScriptRoot 'src\rasterize_line.cpp') `
            (Join-Path $PSScriptRoot 'src\canvas.cpp') `
            -o (Join-Path $taskBuildDir "$taskTestName.exe")
             if ($taskTestName -eq 'rasterize_arc_test') {
            $taskSources += (Join-Path $PSScriptRoot 'src\rasterize_arc.cpp')
        }
        & $taskCompiler.Source -std=c++17 -Wall -Wextra -Wpedantic -g -finput-charset=UTF-8 -fexec-charset=UTF-8 `
            -I (Join-Path $PSScriptRoot 'include') `
            $taskSources `
            -o (Join-Path $taskBuildDir "$taskTestName.exe")
        if ($LASTEXITCODE -ne 0) {
            throw "Test build failed with exit code $LASTEXITCODE."
        }
        & (Join-Path $taskBuildDir "$taskTestName.exe")
        if ($LASTEXITCODE -ne 0) {
            throw "Tests failed with exit code $LASTEXITCODE."
        }
    }
}