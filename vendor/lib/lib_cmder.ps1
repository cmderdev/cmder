$ErrorActionPreference = 'Stop'

function Normalize-PathEntry([string]$Entry) {
    $Entry.Trim([char[]]@(' ', [char]9, [char]34)).Replace('/', '\').TrimEnd([char]92)
}

$selected = Normalize-PathEntry $env:cmderLauncherRoot
$previous = Normalize-PathEntry $env:CMDER_ROOT
$result = $env:cmderLauncherRoot
if ($env:PATH) {
    foreach ($entry in $env:PATH.Split(';')) {
        $directory = Normalize-PathEntry $entry
        if ($directory -ine $selected -and (!$previous -or $directory -ine $previous)) {
            $result += ';' + $entry
        }
    }
}
if ($env:cmderLauncherDelayed -and $result.Contains('!')) {
    # The caller restores delayed expansion before assigning the FOR variable.
    $result = $result.Replace('^', '^^').Replace('!', '^!')
}
[Console]::WriteLine($result)
