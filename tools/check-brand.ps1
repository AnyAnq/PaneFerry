$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$retiredName = [string][char]0x7A97 + [char]0x6E21
$entries = Get-ChildItem -LiteralPath $root -Force | Where-Object Name -NotIn '.git', 'dist', 'out'
$files = foreach ($entry in $entries) {
    if ($entry.PSIsContainer) { Get-ChildItem -LiteralPath $entry.FullName -Force -File -Recurse }
    else { $entry }
}
foreach ($file in $files) {
    $relative = $file.FullName.Substring($root.Length + 1)
    if ($relative.Contains($retiredName)) { throw "Retired product name in path: $relative" }
    if ($file.Extension -in '.png', '.jpg', '.ico', '.avi') { continue }
    if ([IO.File]::ReadAllText($file.FullName).Contains($retiredName)) {
        throw "Retired product name in $relative. Use PaneFerry."
    }
}
