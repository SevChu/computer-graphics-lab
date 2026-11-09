param(
    [switch]$Test,
    [ValidatePattern('^[a-zA-Z0-9_-]+\.exe$')]
    [string]$OutputName = 'graphics_lab.exe'
)

$ErrorActionPreference = 'Stop'

$taskCompiler = Get-Command g++ -ErrorAction Stop
$taskBuildDir = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Force -Path $taskBuildDir | Out-Null

$taskCommonFlags = @('-std=c++17', '-Wall', '-Wextra', '-Wpedantic', '-g',
    '-finput-charset=UTF-8', '-fexec-charset=UTF-8',
    '-I', (Join-Path $PSScriptRoot 'include'),'-lstdc++fs')

$taskAppSources = @(
    'src\main.cpp',
    'src\park_animation.cpp',
    'src\scene.cpp',
    'src\document.cpp',
    'src\rasterize_line.cpp',
    'src\rasterize_arc.cpp',
    'src\rasterize_stroke.cpp',
    'src\arc_by_endpoints.cpp',
    'src\arc_tool.cpp',
    'src\canvas.cpp',
    'src\polygon.cpp',
    'src\scan_convert_polygon.cpp',
    'src\scanline_fill.cpp',
    'src\clip_line.cpp',
    'src\win32_window.cpp'
    'src\win32_document_ui.cpp'
) | ForEach-Object { Join-Path $PSScriptRoot $_ }

& $taskCompiler.Source @taskCommonFlags '-DUNICODE' '-D_UNICODE' '-D_WIN32_WINNT=0x0601' `
    $taskAppSources `
    '-luser32' '-lgdi32' '-lcomdlg32' '-lstdc++fs' `
    '-o' (Join-Path $taskBuildDir $OutputName)

if ($LASTEXITCODE -ne 0) {
    throw "C++ build failed with exit code $LASTEXITCODE."
}

Write-Host "Built: $taskBuildDir\$OutputName"

if ($Test) {
    # 每个测试显式列出所需源文件，避免增量拼接 $taskSources 造成的遗漏。
    $taskTestSources = @{
        'curve_test' = @('src\document.cpp', 'src\scene.cpp', 'src\rasterize_line.cpp', 'src\rasterize_arc.cpp', 'src\rasterize_stroke.cpp', 'src\arc_by_endpoints.cpp', 'src\canvas.cpp', 'src\polygon.cpp', 'src\scan_convert_polygon.cpp', 'src\clip_line.cpp')
        'application_flow_test' = @('src\park_animation.cpp', 'src\document.cpp', 'src\scene.cpp', 'src\main.cpp', 'src\rasterize_line.cpp', 'src\rasterize_arc.cpp', 'src\rasterize_stroke.cpp', 'src\arc_by_endpoints.cpp', 'src\arc_tool.cpp', 'src\canvas.cpp', 'src\polygon.cpp', 'src\scan_convert_polygon.cpp', 'src\scanline_fill.cpp', 'src\clip_line.cpp')
        'scene_test' = @('src\scene.cpp', 'src\rasterize_line.cpp', 'src\rasterize_arc.cpp', 'src\rasterize_stroke.cpp', 'src\arc_by_endpoints.cpp', 'src\arc_tool.cpp', 'src\canvas.cpp', 'src\polygon.cpp', 'src\scan_convert_polygon.cpp', 'src\scanline_fill.cpp', 'src\clip_line.cpp')
        'document_test' = @('src\document.cpp', 'src\scene.cpp', 'src\rasterize_line.cpp', 'src\rasterize_arc.cpp', 'src\rasterize_stroke.cpp', 'src\arc_by_endpoints.cpp', 'src\arc_tool.cpp', 'src\canvas.cpp', 'src\polygon.cpp', 'src\scan_convert_polygon.cpp', 'src\scanline_fill.cpp', 'src\clip_line.cpp')
        'scan_convert_polygon_test' = @('src\scan_convert_polygon.cpp', 'src\polygon.cpp', 'src\rasterize_line.cpp')
        'polygon_test'          = @('src\polygon.cpp', 'src\rasterize_line.cpp')
        'rasterize_line_test'    = @('src\rasterize_line.cpp')
        'canvas_test'            = @('src\canvas.cpp', 'src\rasterize_line.cpp')
        'line_tool_test'         = @()
        'arc_tool_test'          = @('src\arc_tool.cpp')
        'arc3_tool_test'         = @()
        'rasterize_arc_test'     = @('src\rasterize_arc.cpp')
        'rasterize_stroke_test'  = @('src\rasterize_stroke.cpp', 'src\rasterize_line.cpp', 'src\rasterize_arc.cpp')
        'arc_by_endpoints_test'  = @('src\arc_by_endpoints.cpp')
        'scanline_fill_test' = @('src\scanline_fill.cpp', 'src\canvas.cpp')
        'clip_line_test'         = @('src\clip_line.cpp')
    }
    $taskTestSources['park_animation_test'] = @('src\park_animation.cpp', 'src\canvas.cpp', 'src\rasterize_line.cpp', 'src\rasterize_arc.cpp', 'src\rasterize_stroke.cpp', 'src\scan_convert_polygon.cpp', 'src\polygon.cpp', 'src\clip_line.cpp')
    foreach ($taskTestName in $taskTestSources.Keys) {
        $taskSources = @((Join-Path $PSScriptRoot "tests\$taskTestName.cpp"))
        $taskSources += $taskTestSources[$taskTestName] | ForEach-Object { Join-Path $PSScriptRoot $_ }
        & $taskCompiler.Source @taskCommonFlags $taskSources '-lstdc++fs' `
            '-o' (Join-Path $taskBuildDir "$taskTestName.exe")
        if ($LASTEXITCODE -ne 0) {
            throw "Test build failed for $taskTestName with exit code $LASTEXITCODE."
        }
        & (Join-Path $taskBuildDir "$taskTestName.exe")
        if ($LASTEXITCODE -ne 0) {
            throw "Tests failed for $taskTestName with exit code $LASTEXITCODE."
        }
    }
}
