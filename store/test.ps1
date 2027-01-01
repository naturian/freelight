# Installs a package for the test, starts it, tries the startup task and removes it again.
# $Exe is the one with a log (build.sh log), to look into. The one for the Store keeps none.
# For GitHub Actions: it trusts a certificate of its own for the whole computer, which needs an administrator.
param([string]$Exe = 'Freelight.exe', [string]$TaskTest = 'test_startup_task.exe', [string]$Report = 'store-test')
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Report | Out-Null
$Report = (Resolve-Path $Report).Path
$msix = "$Report\Freelight-test.msix"
$bad = @()
function Check([string]$what, [bool]$ok) {
  Write-Host ("{0} {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $what)
  if (!$ok) { $script:bad += $what }
}

& "$PSScriptRoot\build.ps1" -Exe $Exe -Out $msix -Also $TaskTest

$cert = New-SelfSignedCertificate -Type Custom -Subject 'CN=Freelight Test' -KeyUsage DigitalSignature -CertStoreLocation Cert:\CurrentUser\My `
  -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
Export-Certificate -Cert $cert -FilePath "$Report\test.cer" | Out-Null
Import-Certificate -FilePath "$Report\test.cer" -CertStoreLocation Cert:\LocalMachine\TrustedPeople | Out-Null
$sign = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\signtool.exe" | Select-Object -Last 1
& $sign.FullName sign /fd SHA256 /sha1 $cert.Thumbprint $msix
if ($LASTEXITCODE) { throw 'signtool failed.' }

Add-AppxPackage $msix
$package = Get-AppxPackage Freelight.Test
Check 'is installed' ($null -ne $package)
$family = $package.PackageFamilyName
$log = "$env:LOCALAPPDATA\Packages\$family\LocalCache\Local\Freelight\freelight.log"

# As from the Start menu.
Start-Process explorer.exe "shell:AppsFolder\$family!Freelight"
Start-Sleep -Seconds 12
$running = Get-Process Freelight -ErrorAction SilentlyContinue
Check 'runs' ($null -ne $running)
Check 'runs out of the package' ($running.Path -like "$($package.InstallLocation)*")
Check 'its log is in the package' (Test-Path $log)
Check 'its settings are in the package' (Test-Path "$env:LOCALAPPDATA\Packages\$family\LocalCache\Roaming\Freelight\settings.ini")

# Everything the app needs of Windows, asked for in the package.
Invoke-CommandInDesktopPackage -PackageFamilyName $family -AppId Freelight -Command "$($package.InstallLocation)\Freelight.exe" -Args '--quit'
Start-Sleep -Seconds 3
Check 'quits when asked' ($null -eq (Get-Process Freelight -ErrorAction SilentlyContinue))
Invoke-CommandInDesktopPackage -PackageFamilyName $family -AppId Freelight -Command "$($package.InstallLocation)\Freelight.exe" -Args '--background --demo=spotlight'
Start-Sleep -Seconds 9
Invoke-CommandInDesktopPackage -PackageFamilyName $family -AppId Freelight -Command "$($package.InstallLocation)\Freelight.exe" -Args '--quit'
Start-Sleep -Seconds 3
if (Test-Path $log) {
  Copy-Item $log "$Report\freelight.log"
  $text = Get-Content $log -Raw
  Write-Host $text
  Check 'hears of all key presses' ($text -notmatch 'RegisterRawInputDevices failed')
  Check 'draws' ($text -match 'overlay: \d+ frames')
}

$answer = "$Report\startup-task.txt"
Invoke-CommandInDesktopPackage -PackageFamilyName $family -AppId Freelight -Command "$($package.InstallLocation)\test_startup_task.exe" -Args "`"$answer`""
Start-Sleep -Seconds 12
if (Test-Path $answer) { Get-Content $answer | Write-Host }
Check 'startup task' ((Test-Path $answer) -and ((Get-Content $answer -Raw) -match 'PASSED'))

Remove-AppxPackage $package.PackageFullName
Check 'is gone after removing' ($null -eq (Get-AppxPackage Freelight.Test) -and !(Test-Path $log))

if ($bad) { Write-Host "$($bad.Count) failed"; exit 1 }
Write-Host 'all good'
