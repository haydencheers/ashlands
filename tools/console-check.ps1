# Does docs/console.md name every console command of the game, and only those there are? Exit code 0: yes.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools/console-check.ps1
$ErrorActionPreference = "Stop"
$Root = Split-Path $PSScriptRoot
$Code = @{}
foreach ($Folder in "Ashlands\Source", "Ashlands\Plugins\AshImport\Source\AshRuntime")
{
    foreach ($File in Get-ChildItem (Join-Path $Root $Folder) -Recurse -Include *.cpp, *.h)
    {
        $Text = [IO.File]::ReadAllText($File.FullName)
        # FAutoConsoleCommand..., TAutoConsoleVariable<...>: the name is the first text after the bracket.
        foreach ($M in [regex]::Matches($Text, '(?:FAutoConsoleCommand\w*|TAutoConsoleVariable<\w+>|FAutoConsoleVariable\w*)\s+\w+\(\s*TEXT\("(ash\.[\w.]+)"\)', "IgnoreCase"))
        {
            $Name = $M.Groups[1].Value
            if ($Code.ContainsKey($Name)) { Write-Host "Made twice in the code: $Name"; $Twice = $true }  # the later one wins, unseen
            $Code[$Name] = $File.Name
        }
        # AshLook.cpp makes its settings with a macro.
        foreach ($M in [regex]::Matches($Text, '(?m)^ASH_LOOK\((\w+),')) { $Code["ash.Look." + $M.Groups[1].Value] = $File.Name }
    }
}
$Page = [IO.File]::ReadAllText((Join-Path $Root "docs\console.md"))
# A command has a row of its own in a table; whatever else the page names must exist too.
$Rows = @{}; $Named = @{}
foreach ($M in [regex]::Matches($Page, '(?mi)^\| `(ash\.[\w.]*\w)')) { $Rows[$M.Groups[1].Value] = 1 }
foreach ($M in [regex]::Matches($Page, '(?i)\bash\.[a-z][\w.]*\w')) { $Named[$M.Value] = 1 }
$Missing = @($Code.Keys | Where-Object { -not $Rows.ContainsKey($_) } | Sort-Object)
$Unknown = @($Named.Keys | Where-Object { -not $Code.ContainsKey($_) } | Sort-Object)
Write-Host "$($Code.Count) commands in the code, $($Rows.Count) rows on the page"
Write-Host "In the code, not on the page ($($Missing.Count)):"
$Missing | ForEach-Object { Write-Host "  $_  ($($Code[$_]))" }
Write-Host "On the page, not in the code ($($Unknown.Count)):"
$Unknown | ForEach-Object { Write-Host "  $_" }
exit [int]($Code.Count -eq 0 -or $Missing.Count -gt 0 -or $Unknown.Count -gt 0 -or $Twice)
