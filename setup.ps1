# Fetches the decompilation, applies our changes and builds everything. Needed once.
$commit = 'c4356466796c697dfd298010b9bed261f9ed8c6a'
$decomp = Join-Path $PSScriptRoot 'ge007-decomp'
if (Test-Path $decomp) { throw "$decomp already exists. Use .\build.ps1 ge-wii to build again." }
function Invoke-Step([string]$What, [scriptblock]$Command) {
    Write-Host $What
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "Failed: $What" }
}
Invoke-Step 'Fetching the decompilation' { git init -q $decomp }
git -C $decomp config core.autocrlf false
Invoke-Step '  choosing the version' { git -C $decomp fetch -q --depth 1 https://github.com/n64decomp/007.git $commit }
Invoke-Step '  unpacking' { git -C $decomp -c advice.detachedHead=false checkout -q FETCH_HEAD }
Invoke-Step 'Applying our changes' { git -C $decomp apply --unidiff-zero "$PSScriptRoot\ge-wii\patches\ge007-wii.patch" }
Invoke-Step 'Making the function descriptions' { & "$PSScriptRoot\build.ps1" ge-wii protos }
Invoke-Step 'Building' { & "$PSScriptRoot\build.ps1" ge-wii all }
Write-Host 'Done. The next step is .\make-card.ps1'
