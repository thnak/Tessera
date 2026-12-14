# SPDX-License-Identifier: MIT
param([switch]$Check, [int]$Jobs = 0)

$root = Split-Path -Parent $PSScriptRoot

$clangFormat = $env:CLANG_FORMAT
$cmd = $null
if (-not $clangFormat) {
    $cmd = Get-Command clang-format -ErrorAction SilentlyContinue
}
if ($cmd) {
    $clangFormat = $cmd.Source
}
if (-not $clangFormat) {
    $candidates = @(
        'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\Llvm\x64\bin\clang-format.exe',
        'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Tools\Llvm\x64\bin\clang-format.exe',
        'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\clang-format.exe',
        'C:\Program Files\LLVM\bin\clang-format.exe'
    )
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) {
            $clangFormat = $candidate
            break
        }
    }
}

if (-not $clangFormat) {
    Write-Error 'clang-format not found. Install LLVM or set PATH.'
    exit 1
}

# Warn (but do not fail) when the formatter differs from the pinned version; the format-version gate
# in scripts/gates.py is the enforcement point.
$python = Get-Command python -ErrorAction SilentlyContinue
if ($python) {
    $previousClangFormat = $env:CLANG_FORMAT
    $env:CLANG_FORMAT = $clangFormat
    & $python.Source -B (Join-Path $PSScriptRoot 'check_format_version.py') *> $null
    $versionStatus = $LASTEXITCODE
    if ($previousClangFormat) {
        $env:CLANG_FORMAT = $previousClangFormat
    } else {
        Remove-Item Env:CLANG_FORMAT -ErrorAction SilentlyContinue
    }
    if ($versionStatus -ne 0) {
        Write-Warning 'clang-format does not match tools/format-version.txt; run: python -B scripts/check_format_version.py'
    }
}

$extensions = @('.cpp', '.hpp', '.h', '.cc', '.cxx')
# Directory names never descended into, at any depth below the root. Dot-directories (.git, .claude
# with its agent worktrees, .codegraph) hold full copies of the tree or tool state, never source;
# pruning them while walking is what keeps a check from formatting every worktree too.
$skipDirs = @('build', 'node_modules')
$skipPaths = @(
    # Golden files are generated text and must stay byte-identical to the generator output.
    'tests\golden',
    'third_party\stb', 'third_party\cgltf', 'third_party\volk', 'third_party\vma', 'third_party\yoga'
) | ForEach-Object { Join-Path $root $_ }
$files = New-Object System.Collections.Generic.List[string]
$pending = New-Object System.Collections.Generic.Stack[string]
$pending.Push($root)
while ($pending.Count -gt 0) {
    $dir = $pending.Pop()
    foreach ($sub in [System.IO.Directory]::EnumerateDirectories($dir)) {
        $name = [System.IO.Path]::GetFileName($sub)
        if ($name.StartsWith('.') -or $skipDirs -contains $name -or $skipPaths -contains $sub) {
            continue
        }
        # The emitted icon set (tessera icons add) is generated text, like the goldens.
        if ($name -eq 'icons' -and [System.IO.Path]::GetFileName([System.IO.Path]::GetDirectoryName($dir)) -eq 'packages') {
            continue
        }
        $pending.Push($sub)
    }
    foreach ($file in [System.IO.Directory]::EnumerateFiles($dir)) {
        if ($extensions -contains [System.IO.Path]::GetExtension($file)) {
            $files.Add($file)
        }
    }
}

# clang-format runs in batches of files, $Jobs batches at once (default: every core), like the
# xargs -P in format.sh: one process per file made a full check take minutes on Windows.
if ($Jobs -le 0) {
    $Jobs = [Environment]::ProcessorCount
}
$mode = if ($Check) { @('--dry-run', '--Werror') } else { @('-i') }
$batchSize = 24
$paths = @($files)
$running = New-Object System.Collections.Generic.List[System.Diagnostics.Process]
$failed = 0
for ($start = 0; $start -lt $paths.Count; $start += $batchSize) {
    $end = [Math]::Min($start + $batchSize, $paths.Count) - 1
    $argList = @($mode) + @('--style=file') + @($paths[$start..$end] | ForEach-Object { '"' + $_ + '"' })
    while ($running.Count -ge $Jobs) {
        $done = $running | Where-Object { $_.HasExited }
        if (-not $done) {
            Start-Sleep -Milliseconds 20
            continue
        }
        foreach ($process in @($done)) {
            if ($process.ExitCode -ne 0) { $failed++ }
            [void]$running.Remove($process)
        }
    }
    $process = Start-Process -FilePath $clangFormat -ArgumentList $argList -NoNewWindow -PassThru
    # Reading Handle while the process runs is what makes ExitCode available after it exits; without
    # it Windows PowerShell reports a null exit code, which compares as a failure.
    $null = $process.Handle
    $running.Add($process)
}
foreach ($process in $running) {
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { $failed++ }
}

if ($failed -gt 0) {
    Write-Error "$failed batch(es) of up to $batchSize file(s) failed formatting."
    exit 1
}

Write-Output "Formatted/checked $($files.Count) file(s)."
