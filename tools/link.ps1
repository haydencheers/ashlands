# Talks to a game started with -AshLink=<port> (docs/testing.md "The live link").
#   .\tools\link.ps1 state
#   .\tools\link.ps1 ask "gold" "item torch_01"
#   .\tools\link.ps1 do "face fargoth" "press E" "expect speaker == fargoth"
#   .\tools\link.ps1 picture out.png
param([Parameter(Mandatory, Position = 0)][ValidateSet("state", "ask", "do", "log", "picture")][string]$What,
      [Parameter(Position = 1, ValueFromRemainingArguments)][string[]]$Lines, [int]$Port = 8091)
$ErrorActionPreference = "Stop"
$At = "http://localhost:$Port"
if ($What -in "state", "log") { Invoke-RestMethod "$At/$What" -TimeoutSec 30; exit }
if ($What -eq "picture") {
    $Ask = '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"picture"}}'
    $R = Invoke-RestMethod "$At/mcp" -Method Post -ContentType "application/json" -Body $Ask -TimeoutSec 30
    if ($R.result.isError) { throw $R.result.content[0].text }
    $File = if ($Lines) { $Lines[0] } else { "link.png" }
    $File = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($File)
    [IO.File]::WriteAllBytes($File, [Convert]::FromBase64String($R.result.content[0].data)); $File; exit
}
$Body = [Text.Encoding]::UTF8.GetBytes(($Lines -join "`n"))
Invoke-RestMethod "$At/$What" -Method Post -ContentType "text/plain; charset=utf-8" -Body $Body -TimeoutSec 150
