[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path $PSScriptRoot -Parent
$testRoot = Join-Path ([System.IO.Path]::GetTempPath()) "cmder nix tools $([guid]::NewGuid())"
$cmdExecutable = Join-Path ([Environment]::SystemDirectory) 'cmd.exe'
$baselinePath = "$([Environment]::SystemDirectory);$(Split-Path (Get-Command powershell.exe).Source -Parent)"
$cases = @(
    @{ Name = 'default'; Value = ''; Arguments = ''; Mode = 1 },
    @{ Name = 'environment zero'; Value = '0'; Arguments = ''; Mode = 0 },
    @{ Name = 'environment one'; Value = '1'; Arguments = ''; Mode = 1 },
    @{ Name = 'environment two'; Value = '2'; Arguments = ''; Mode = 2 },
    @{ Name = 'argument zero overrides two'; Value = '2'; Arguments = '/nix_tools 0'; Mode = 0 },
    @{ Name = 'argument one overrides zero'; Value = '0'; Arguments = '/nix_tools 1'; Mode = 1 },
    @{ Name = 'argument two overrides zero'; Value = '0'; Arguments = '/nix_tools 2'; Mode = 2 }
)

try {
    foreach ($case in $cases) {
        $cmderRoot = Join-Path $testRoot $case.Name
        $gitRoot = Join-Path $cmderRoot 'test git'
        foreach ($directory in @('bin', 'config', 'vendor\bin', 'vendor\lib', 'vendor\psmodules',
                'test git\cmd', 'test git\mingw32\bin', 'test git\usr\bin')) {
            $null = New-Item -ItemType Directory -Path (Join-Path $cmderRoot $directory) -Force
        }
        foreach ($file in @('vendor\init.cmd', 'vendor\user_init.cmd.template',
                'vendor\bin\cexec.cmd', 'vendor\bin\create-cmdercfg.ps1', 'vendor\psmodules\Cmder.ps1')) {
            Copy-Item -LiteralPath (Join-Path $repoRoot $file) -Destination (Join-Path $cmderRoot $file)
        }
        Copy-Item -Path (Join-Path $repoRoot 'vendor\lib\*.cmd') -Destination (Join-Path $cmderRoot 'vendor\lib')
        # Explicit Git selection only checks existence; no Git executable is run.
        Set-Content -LiteralPath (Join-Path $gitRoot 'cmd\git.exe') -Value '' -Encoding Ascii
        foreach ($file in @('user_aliases.cmd', 'user_profile.cmd')) {
            Set-Content -LiteralPath (Join-Path $cmderRoot "config\$file") -Value '@exit /b 0' -Encoding Ascii
        }

        foreach ($startup in @('initial', 'generated')) {
            $startInfo = New-Object System.Diagnostics.ProcessStartInfo
            $startInfo.FileName = $cmdExecutable
            $startInfo.Arguments = '/d /v:off /c call "{0}\vendor\init.cmd" {1} & set PATH' -f $cmderRoot, $case.Arguments
            $startInfo.UseShellExecute = $false
            $startInfo.CreateNoWindow = $true
            $startInfo.RedirectStandardOutput = $true
            $startInfo.RedirectStandardError = $true
            foreach ($name in @($startInfo.EnvironmentVariables.Keys)) {
                if ($name -like 'CMDER_*' -or $name -in @('GIT_INSTALL_ROOT', 'git_locale', 'nix_tools',
                        'user_aliases', 'aliases', 'fast_init', 'max_depth', 'debug_output', 'verbose_output')) {
                    $startInfo.EnvironmentVariables.Remove($name)
                }
            }
            $startInfo.EnvironmentVariables['CMDER_ROOT'] = $cmderRoot
            $startInfo.EnvironmentVariables['CMDER_CLINK'] = '0'
            $startInfo.EnvironmentVariables['CMDER_ALIASES'] = '0'
            $startInfo.EnvironmentVariables['GIT_INSTALL_ROOT'] = $gitRoot
            $startInfo.EnvironmentVariables['PROCESSOR_ARCHITECTURE'] = 'x86'
            $startInfo.EnvironmentVariables['LANG'] = 'en_US.UTF-8'
            $startInfo.EnvironmentVariables['PATH'] = $baselinePath
            $startInfo.EnvironmentVariables['nix_tools'] = $case.Value

            $process = New-Object System.Diagnostics.Process
            $process.StartInfo = $startInfo
            try {
                $null = $process.Start()
                $output = $process.StandardOutput.ReadToEnd()
                $errors = $process.StandardError.ReadToEnd()
                $process.WaitForExit()
                if ($process.ExitCode -ne 0 -or $errors) {
                    throw "$($case.Name), ${startup}: startup failed (exit $($process.ExitCode)). $errors $output"
                }
            }
            finally {
                $process.Dispose()
            }

            $pathLine = $output -split '\r?\n' | Where-Object { $_ -match '^PATH=' } | Select-Object -Last 1
            if (-not $pathLine) {
                throw "$($case.Name), ${startup}: no PATH returned. $output"
            }
            $entries = $pathLine.Substring('PATH='.Length) -split ';'
            $windowsIndex = [array]::IndexOf($entries, [Environment]::SystemDirectory)
            if ($windowsIndex -lt 0 -or $entries -notcontains "$gitRoot\cmd") {
                throw "$($case.Name), ${startup}: Windows or Git command path lost. $pathLine"
            }
            foreach ($toolPath in @("$gitRoot\mingw32\bin", "$gitRoot\usr\bin")) {
                $index = [array]::IndexOf($entries, $toolPath)
                if (($case.Mode -eq 0 -and $index -ge 0) -or
                    ($case.Mode -eq 1 -and $index -le $windowsIndex) -or
                    ($case.Mode -eq 2 -and ($index -lt 0 -or $index -ge $windowsIndex))) {
                    throw "$($case.Name), ${startup}: incorrect tool path position. $pathLine"
                }
            }
            if (-not (Test-Path -LiteralPath (Join-Path $cmderRoot 'config\user_init.cmd'))) {
                throw "$($case.Name), ${startup}: user_init.cmd was not generated."
            }
            Write-Host "Passed: $($case.Name), $startup startup"
        }
    }
}
finally {
    if (Test-Path -LiteralPath $testRoot) {
        Remove-Item -LiteralPath $testRoot -Recurse -Force
    }
}
