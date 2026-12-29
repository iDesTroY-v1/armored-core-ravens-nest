<#
  Keeps the game apart from its source code: the program, the discs and the saves go into
  "Armored Core Gen 1 Trilogy" next to this folder, and files that are no longer needed into
  "Old files (safe to delete)". Nothing is deleted or overwritten. Safe to run again.
#>
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$name = 'Armored Core Gen 1 Trilogy'
$top = Split-Path (Get-Location).Path
$play = Join-Path $top $name
$old = Join-Path $top 'Old files (safe to delete)'

try {
    if (-not (Test-Path -LiteralPath $play)) { New-Item -ItemType Directory -Path $play | Out-Null }
    foreach ($item in 'game', 'Saves', "$name.exe") {
        $to = Join-Path $play $item
        if (-not (Test-Path -LiteralPath $item)) { continue }
        if (Test-Path -LiteralPath $to) {
            Write-Host "Left where it is, the play folder has one already: $item" -ForegroundColor Yellow
            continue
        }
        Move-Item -LiteralPath $item -Destination $to
        Write-Host "Moved to the play folder: $item"
    }
    $junk = 'acrecomp.exe', 'Armored Core.exe', 'Project Phantasma.exe', 'input_test.exe', 'acrecomp.ini', 'acrecomp.log',
            'saves-phantasma', 'moa-code', 'test-disc', 'get_moa_code.py', 'Get MoA code.cmd', 'pack_disc.py',
            'Pack test disc.cmd', 'Add Master of Arena.cmd'
    foreach ($item in $junk) {
        if (-not (Test-Path -LiteralPath $item)) { continue }
        if (-not (Test-Path -LiteralPath $old)) { New-Item -ItemType Directory -Path $old | Out-Null }
        $to = Join-Path $old $item
        for ($n = 2; Test-Path -LiteralPath $to; $n++) { $to = Join-Path $old "$n $item" }
        Move-Item -LiteralPath $item -Destination $to
        Write-Host "Set aside: $item"
    }
} catch {
    Write-Host ""
    Write-Host "Stopped: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "Close the game and any open file from this folder, then run this again. Nothing was deleted."
    exit 1
}
Write-Host ""
Write-Host "All done. Play from: $play" -ForegroundColor Green
