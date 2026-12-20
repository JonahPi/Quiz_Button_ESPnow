# Build and flash with Arduino CLI (needs the esp32:esp32 3.x core).
# The hub also needs the libraries "ESP Async WebServer", "Async TCP" and "ArduinoJson";
# flashing it writes the web files in data/ to the LittleFS partition.
#   .\tools\build.ps1 hub              compile only
#   .\tools\build.ps1 hub  COM11       compile and flash
#   .\tools\build.ps1 node COM12
#   .\tools\build.ps1 node COM12 -Pixels 16     buzzer with a 16 pixel NeoPixel ring
param(
    [Parameter(Mandatory)][ValidateSet('hub', 'node')][string]$Role,
    [string]$Port,
    [ValidateRange(1, 64)][int]$Pixels = 1
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$srcDir = @{ hub = 'hub'; node = 'buzzer' }[$Role]

# Arduino CLI wants a sketch folder, so assemble one from the shared source tree.
$sketch = Join-Path $env:TEMP "quizbuzz\$Role"
if (Test-Path $sketch) { Remove-Item -Recurse -Force $sketch }
New-Item -ItemType Directory -Force $sketch | Out-Null
Copy-Item "$root\include\*.h", "$root\src\$srcDir\*" $sketch
Set-Content "$sketch\$Role.ino" '// setup() and loop() are in main.cpp'

# ESP32-S3 SuperMini: 4 MB flash, native USB serial
$fqbn = 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=default'
$cliArgs = @('compile', '--fqbn', $fqbn, '--warnings', 'default')
if ($Pixels -gt 1) { $cliArgs += @('--build-property', "compiler.cpp.extra_flags=-DNEO_PIXELS=$Pixels") }
if ($Port) { $cliArgs += @('--upload', '--port', $Port) }
arduino-cli @cliArgs $sketch
if ($LASTEXITCODE -ne 0 -or $Role -ne 'hub') { exit $LASTEXITCODE }

# Web files: offset and size of the "spiffs" partition in default.csv
$tools = "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools"
$mklittlefs = (Get-ChildItem "$tools\mklittlefs\*\mklittlefs.exe" | Select-Object -Last 1).FullName
$esptool = (Get-ChildItem "$tools\esptool_py\*\esptool.exe" | Select-Object -Last 1).FullName
$image = Join-Path $env:TEMP 'quizbuzz\littlefs.bin'
& $mklittlefs -c "$root\data" -s 0x160000 -b 4096 -p 256 $image
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Port) { & $esptool --chip esp32s3 --port $Port write-flash 0x290000 $image }
exit $LASTEXITCODE
