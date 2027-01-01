# Makes the package for the Microsoft Store out of dist\Freelight.exe. Needs the Windows SDK.
#   store\build.ps1 -Name 12345naturian.Freelight -Publisher "CN=..." -PublisherDisplayName naturian
# The three values are in Partner Center: Product management -> View app identity details.
# The Store signs the package itself. Without values it gets those for the test (store\test.ps1).
param(
  [string]$Name = 'Freelight.Test',
  [string]$Publisher = 'CN=Freelight Test',
  [string]$PublisherDisplayName = 'Freelight Test',
  [string]$Version = '1.1.0',
  [string]$Exe = "$PSScriptRoot\..\dist\Freelight.exe",
  [string]$Out = "$PSScriptRoot\..\dist\Freelight.msix",
  [string[]]$Also = @()  # more files to pack, for the test
)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^[1-9]\d*\.\d+\.\d+$') { throw "Version: three numbers, the first not 0. The Store keeps the fourth for itself." }

$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" | Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1
if (!$sdk) { throw 'The Windows SDK is missing.' }
$bin = $sdk.DirectoryName

$root = Join-Path ([IO.Path]::GetTempPath()) "freelight-msix-$PID"
New-Item -ItemType Directory -Force "$root\package\Assets" | Out-Null
try {
  Copy-Item $Exe "$root\package\Freelight.exe"
  foreach ($file in $Also) { Copy-Item $file "$root\package\" }
  Copy-Item "$PSScriptRoot\Assets\*.png" "$root\package\Assets\"

  $xml = [IO.File]::ReadAllText("$PSScriptRoot\AppxManifest.xml")
  $values = @{ NAME = $Name; PUBLISHER = $Publisher; PUBLISHER_DISPLAY_NAME = $PublisherDisplayName; VERSION = "$Version.0" }
  foreach ($key in $values.Keys) { $xml = $xml.Replace("@$key@", [Security.SecurityElement]::Escape($values[$key])) }
  [IO.File]::WriteAllText("$root\package\AppxManifest.xml", $xml)

  # The index of the pictures in their sizes. In one package, not split by scale and language.
  & "$bin\makepri.exe" createconfig /cf "$root\pri.xml" /dq en-US /o | Out-Null
  $pri = [xml](Get-Content "$root\pri.xml")
  $split = $pri.resources.SelectSingleNode('packaging')
  if ($split) { [void]$pri.resources.RemoveChild($split) }
  $pri.Save("$root\pri.xml")
  & "$bin\makepri.exe" new /pr "$root\package" /cf "$root\pri.xml" /mn "$root\package\AppxManifest.xml" /of "$root\package\resources.pri" /o | Out-Null
  if ($LASTEXITCODE) { throw 'makepri failed.' }

  New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
  & "$bin\makeappx.exe" pack /d "$root\package" /p $Out /o | Select-Object -Last 1
  if ($LASTEXITCODE) { throw 'makeappx failed.' }
} finally {
  Remove-Item -Recurse -Force $root
}
