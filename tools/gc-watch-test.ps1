param([Parameter(Mandatory = $true)][string]$Output)

$ErrorActionPreference = "Stop"
$repo = Split-Path $PSScriptRoot -Parent
$outputPath = [System.IO.Path]::GetFullPath($Output)
if (Test-Path -LiteralPath $outputPath) { throw "Output must be a new directory: $outputPath" }
New-Item -ItemType Directory -Path $outputPath | Out-Null
$fixtures = Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot "gc-watch-fixtures") -Filter "*.smali" | ForEach-Object { $_.FullName }
& python (Join-Path $PSScriptRoot "dexasm.py") asm -o (Join-Path $outputPath "gc-watch.dex") $fixtures
if ($LASTEXITCODE -ne 0) { throw "Could not assemble the collector fixtures." }
$command = @'
set -e
find core/src core/third_party/zlib -type d | sed s,^,/out/obj/, | xargs mkdir -p
find core/src -maxdepth 3 -name '*.c' ! -name mg_diag.c | sort | xargs -P 8 -I{} gcc -std=gnu11 -D_GNU_SOURCE -O2 -g -w -Icore/third_party/zlib -c {} -o /out/obj/{}.o
find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' | xargs -P 8 -I{} gcc -std=gnu11 -O2 -w -Icore/third_party/zlib -c {} -o /out/obj/{}.o
gcc -std=gnu11 -D_GNU_SOURCE -O2 -g -Wall -Wextra -c tools/gc-watch-test.c -o /out/main.o
find /out/obj -name '*.o' > /out/link.rsp
gcc -o /out/gc-watch-test /out/main.o @/out/link.rsp -lm -lpthread -ldl
/out/gc-watch-test /out/gc-watch.dex > /out/gc-watch.log 2>&1
grep -Eq 'gc barrier: .*pending_objects=[1-9][0-9]*' /out/gc-watch.log
grep -Eq 'gc barrier: .*precleaned_objects=[1-9][0-9]*' /out/gc-watch.log
grep -Eq 'gc barrier: .*classes_alongside_ms=[0-9]' /out/gc-watch.log
grep -Eq 'gc barrier: .*dirty_classes=[1-9]' /out/gc-watch.log
grep -Eq 'gc barrier: .*marked_alongside_ms=[0-9]' /out/gc-watch.log
grep -Eq 'gc barrier: .*sweep_alongside_ms=[0-9.]+ sweep_end_locked_ms=[0-9.]+ decommitted_blocks=[0-9]' /out/gc-watch.log
grep -Eq 'gc: alongside the app: .*sweep [0-9.]+ by [0-9]+ alongside the app, the heap locked' /out/gc-watch.log
MEGLER_GC_VERIFY_STATICS=1 MEGLER_JIT_THRESHOLD=0 /out/gc-watch-test /out/gc-watch.dex roots > /out/gc-watch-interp.log 2>&1
MEGLER_GC_VERIFY_STATICS=1 MEGLER_JIT_THRESHOLD=1 MEGLER_JIT_TRACE=1 /out/gc-watch-test /out/gc-watch.dex roots > /out/gc-watch-jit.log 2>&1
grep -Eq 'jit: (L)?t/WatchStatics;?\.set' /out/gc-watch-jit.log
for log in /out/gc-watch-interp.log /out/gc-watch-jit.log; do
  grep -q 'statics verified: 0 missed' "$log"
  if grep -Eq 'statics verified: [1-9]|statics missed:' "$log"; then grep -E 'statics (verified|missed)' "$log" | head; exit 1; fi
  grep -Eq 'gc barrier: .*dirty_classes=[1-9]' "$log"
done
MEGLER_GC_VERIFY_LARGE=1 /out/gc-watch-test /out/gc-watch.dex large > /out/gc-watch-large.log 2>&1
grep -q 'large verified: 0 missed' /out/gc-watch-large.log
if grep -Eq 'large verified: [1-9]|large missed:' /out/gc-watch-large.log; then grep -E 'large (verified|missed)' /out/gc-watch-large.log | head; exit 1; fi
/out/gc-watch-test /out/gc-watch.dex sweep > /out/gc-watch-sweep.log 2>&1
grep -Eq 'sweep alongside: rounds=[0-9]+ made=[1-9][0-9]* bad=0' /out/gc-watch-sweep.log
grep -Eq 'gc barrier: .*first_to_stop_ms=[0-9.]+ second_to_stop_ms=[0-9.]+ first_resume_ms=[0-9.]+ second_resume_ms=[0-9.]+ threads_stopped=[1-9][0-9]* threads_held=[0-9]+' /out/gc-watch.log
grep -Eq 'gc barrier: .*dvm_stacks_skipped=[1-9][0-9]*' /out/gc-watch.log
grep -Eq 'safe: .* [1-9][0-9]* of [0-9]+ threads held where they waited \(at most [1-9][0-9]* of [0-9]+ at once[^)]*\), 0 found freed or changed' /out/gc-watch.log
/out/gc-watch-test /out/gc-watch.dex safe > /out/gc-watch-safe.log 2>&1
grep -Eq 'safe: .* [1-9][0-9]* of [0-9]+ threads held where they waited \(at most [1-9][0-9]* of [0-9]+ at once[^)]*\), 0 found freed or changed' /out/gc-watch-safe.log
grep -Eq 'gc barrier: .*dvm_stacks_skipped=[1-9][0-9]*' /out/gc-watch-safe.log
/out/gc-watch-test /out/gc-watch.dex stops > /out/gc-watch-stops.log 2>&1
grep -Eq 'stops: threads=[0-9]+ held=[1-9]' /out/gc-watch-stops.log
grep -E 'gc pause:|reuse round|roots alongside|large alongside|sweep alongside|^safe:|benchmark live|stw round|checks|line [0-9]+' /out/gc-watch.log
grep -hE 'roots alongside|large alongside|sweep alongside|^safe:|^stops:|checks|line [0-9]+' /out/gc-watch-interp.log /out/gc-watch-jit.log /out/gc-watch-large.log /out/gc-watch-sweep.log /out/gc-watch-safe.log /out/gc-watch-stops.log
'@
$command = $command.Replace("`r`n", "`n")
& docker run --rm --mount "type=bind,src=$repo,dst=/workspace,readonly" --mount "type=bind,src=$outputPath,dst=/out" -w /workspace gcc:14 bash -lc $command
if ($LASTEXITCODE -ne 0) { throw "Collector watch tests failed ($LASTEXITCODE); see gc-watch.log." }
