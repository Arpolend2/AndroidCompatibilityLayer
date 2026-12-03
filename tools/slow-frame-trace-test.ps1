param([Parameter(Mandatory = $true)][string]$Output)

$ErrorActionPreference = "Stop"
$repo = Split-Path $PSScriptRoot -Parent
$outputPath = [System.IO.Path]::GetFullPath($Output)
if (Test-Path -LiteralPath $outputPath) { throw "Output must be a new directory: $outputPath" }
New-Item -ItemType Directory -Path $outputPath | Out-Null
& python (Join-Path $PSScriptRoot "dexasm.py") asm -o (Join-Path $outputPath "slow-frame.dex") (Join-Path $repo "core\tests\frame-trace\SlowFrame.smali")
if ($LASTEXITCODE -ne 0) { throw "Could not assemble slow-frame fixture." }
$command = @'
set -e
find core/src core/third_party/zlib -type d | sed s,^,/out/obj/, | xargs mkdir -p
find core/src -maxdepth 3 -name '*.c' ! -name mg_diag.c | sort | xargs -P 8 -I{} gcc -std=gnu11 -D_GNU_SOURCE -O1 -g -w -Icore/third_party/zlib -c {} -o /out/obj/{}.o
find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' | xargs -P 8 -I{} gcc -std=gnu11 -O1 -w -Icore/third_party/zlib -c {} -o /out/obj/{}.o
gcc -std=gnu11 -D_GNU_SOURCE -O1 -g -Wall -Wextra -c tools/slow-frame-trace-test.c -o /out/main.o
find /out/obj -name '*.o' > /out/link.rsp
gcc -o /out/slow-frame-test /out/main.o @/out/link.rsp -lm -lpthread -ldl
timeout 30s /out/slow-frame-test /out/slow-frame.dex > /out/slow-frame.log 2>&1 || { tail -80 /out/slow-frame.log; exit 1; }
mkdir -p /out/serial/flags
touch /out/serial/flags/no-parallel-gc
timeout 30s /out/slow-frame-test /out/slow-frame.dex /out/serial > /out/slow-frame-serial.log 2>&1 || { tail -80 /out/slow-frame-serial.log; exit 1; }
grep -E 'gc interval:|gc breakdown:|checks' /out/slow-frame.log /out/slow-frame-serial.log
# end
'@
$command = $command.Replace("`r`n", "`n")
$command | & docker run --rm --network none -i --mount "type=bind,src=$repo,dst=/workspace,readonly" --mount "type=bind,src=$outputPath,dst=/out" -w /workspace gcc:14 bash -s
if ($LASTEXITCODE -ne 0) { throw "Slow-frame tests failed ($LASTEXITCODE); see slow-frame.log." }
