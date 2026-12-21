# Claude Code runs this script after an agent writes or edits a file: see the
# PostToolUse hook in .claude/settings.json. It lays out a C++ file of include,
# src or tests as .clang-format says, with the clang-format that Visual Studio
# 2026 installs.
#
# It never stops the agent. When it changed the file, or could not format it, it
# tells the agent so. A file changed in another way (a script, a command) does not
# come here: .claude/rules/cpp.md asks the agent to format it.

# What Claude Code gives on the standard input: the tool call, as JSON in UTF-8.
function Read-ToolCall {
    $reader = New-Object System.IO.StreamReader([Console]::OpenStandardInput(), [System.Text.Encoding]::UTF8)
    return $reader.ReadToEnd() | ConvertFrom-Json
}

# Tells the agent something, in the form Claude Code reads on the standard output.
function Write-Note([string] $text) {
    $note = @{ hookSpecificOutput = @{ hookEventName = 'PostToolUse'; additionalContext = $text } }
    $bytes = [System.Text.Encoding]::UTF8.GetBytes(($note | ConvertTo-Json -Compress))
    $output = [Console]::OpenStandardOutput()
    $output.Write($bytes, 0, $bytes.Length)
    $output.Flush()
}

# The clang-format of Visual Studio 2026. Nothing when it is missing.
function Find-ClangFormat {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        return $null
    }
    $visual_studio = & $vswhere -latest -products * -version '[18,19)' -property installationPath -utf8 |
        Select-Object -First 1
    if (-not $visual_studio) {
        return $null
    }
    $clang_format = Join-Path $visual_studio 'VC\Tools\Llvm\x64\bin\clang-format.exe'
    if (-not (Test-Path -LiteralPath $clang_format)) {
        return $null
    }
    return $clang_format
}

try {
    $call = Read-ToolCall
    $file = $call.tool_response.filePath
    if (-not $file) {
        $file = $call.tool_input.file_path
    }
    if (-not $file) {
        exit 0
    }

    # Only the C++ files that .clang-format and the rules cover.
    $root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\')
    $file = [System.IO.Path]::GetFullPath($file)
    if (-not $file.StartsWith($root + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        exit 0
    }
    $name = $file.Substring($root.Length + 1).Replace('\', '/')
    if ($name -notmatch '^(include|src|tests)/.+\.(h|cpp)$' -or -not (Test-Path -LiteralPath $file)) {
        exit 0
    }

    $clang_format = Find-ClangFormat
    if (-not $clang_format) {
        Write-Note ("The clang-format of Visual Studio 2026 was not found, so $name was not formatted. " +
            'Format it yourself, as .claude/rules/cpp.md says.')
        exit 0
    }
    $before = (Get-FileHash -LiteralPath $file).Hash
    & $clang_format -i --style=file --fallback-style=none $file
    if ($LASTEXITCODE -ne 0) {
        Write-Note ("clang-format failed on $name (exit code $LASTEXITCODE), so it may not be formatted. " +
            'Format it yourself, as .claude/rules/cpp.md says.')
        exit 0
    }
    if ((Get-FileHash -LiteralPath $file).Hash -ne $before) {
        Write-Note "clang-format changed the layout of $name after your edit: read the file again before you change it."
    }
} catch {
    Write-Note ("The hook that formats C++ files failed: $($_.Exception.Message) " +
        'Format the file you changed yourself, as .claude/rules/cpp.md says.')
}
exit 0
