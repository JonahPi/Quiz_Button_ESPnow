# Build and flash with Arduino CLI (needs the esp32:esp32 3.x core).
#   .\tools\build.ps1 hub              compile only
#   .\tools\build.ps1 hub  COM11       compile and flash
#   .\tools\build.ps1 node COM12
param(
    [Parameter(Mandatory)][ValidateSet('hub', 'node')][string]$Role,
    [string]$Port
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$srcDir = @{ hub = 'hub'; node = 'buzzer' }[$Role]

# Arduino CLI wants a sketch folder, so assemble one from the shared source tree.
$sketch = Join-Path $env:TEMP "quizbuzz\$Role"
if (Test-Path $sketch) { Remove-Item -Recurse -Force $sketch }
New-Item -ItemType Directory -Force $sketch | Out-Null
Copy-Item "$root\include\*.h", "$root\src\$srcDir\main.cpp" $sketch
Set-Content "$sketch\$Role.ino" '// setup() and loop() are in main.cpp'

# ESP32-S3 SuperMini: 4 MB flash, native USB serial
$fqbn = 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=default'
$cliArgs = @('compile', '--fqbn', $fqbn, '--warnings', 'default')
if ($Port) { $cliArgs += @('--upload', '--port', $Port) }
arduino-cli @cliArgs $sketch
exit $LASTEXITCODE
