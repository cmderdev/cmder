[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$helper = Join-Path $PSScriptRoot '..\vendor\lib\lib_cmder.cmd'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$cases = @(
    @{ Name = 'replace roots'; Previous = 'C:\Old Cmder'; Path = "C:\Tools;`"$($root.ToUpperInvariant().Replace('\', '/'))/`"; C:\OLD CMDER\ ;C:\Other;;"; Expected = "$root;C:\Tools;C:\Other;;" },
    @{ Name = 'empty PATH'; Previous = ''; Path = ''; Expected = $root },
    @{ Name = 'empty entries'; Previous = ''; Path = ';C:\Tools;'; Expected = "$root;;C:\Tools;" },
    @{ Name = 'literal metacharacters'; Previous = ''; Path = 'C:\Tools & More;C:\Bang!Name;C:\100%Tools;C:\Caret^Name'; Expected = "$root;C:\Tools & More;C:\Bang!Name;C:\100%Tools;C:\Caret^Name" },
    @{ Name = 'quoted metacharacters'; Previous = ''; Path = '"C:\Tools & More";"C:\Bang!Name"'; Expected = "$root;`"C:\Tools & More`";`"C:\Bang!Name`"" }
)

foreach ($case in $cases) {
    foreach ($delayedExpansion in @('off', 'on')) {
        $startInfo = New-Object System.Diagnostics.ProcessStartInfo
        $startInfo.FileName = Join-Path ([Environment]::SystemDirectory) 'cmd.exe'
        $startInfo.Arguments = '/d /v:{0} /c call "{1}" "{2}" && set CMDER_ROOT && set PATH' -f $delayedExpansion, $helper, $root
        $startInfo.UseShellExecute = $false
        $startInfo.CreateNoWindow = $true
        $startInfo.RedirectStandardOutput = $true
        $startInfo.RedirectStandardError = $true
        $startInfo.EnvironmentVariables['CMDER_ROOT'] = $case.Previous
        $startInfo.EnvironmentVariables['PATH'] = $case.Path

        $process = New-Object System.Diagnostics.Process
        $process.StartInfo = $startInfo
        try {
            $null = $process.Start()
            $output = $process.StandardOutput.ReadToEnd()
            $errors = $process.StandardError.ReadToEnd()
            $process.WaitForExit()
            if ($process.ExitCode -ne 0 -or $errors) {
                throw "$($case.Name) (delayed expansion $delayedExpansion): helper failed. $errors $output"
            }
            $actual = @{}
            foreach ($line in ($output -split '\r?\n')) {
                if ($line -match '^(CMDER_ROOT|PATH)=(.*)$') {
                    $actual[$Matches[1]] = $Matches[2]
                }
            }
            if ($actual.CMDER_ROOT -cne $root -or $actual.PATH -cne $case.Expected) {
                throw "$($case.Name) (delayed expansion $delayedExpansion): unexpected environment. $output"
            }
            Write-Output "Passed: $($case.Name) (delayed expansion $delayedExpansion)"
        }
        finally {
            $process.Dispose()
        }
    }
}
