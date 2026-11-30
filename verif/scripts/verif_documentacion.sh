#!/usr/bin/env bash
set -uo pipefail
cd "$(dirname "$0")/../.."
run="verif/results/$(date -u +%Y%m%dT%H%M%SZ)"
mkdir -p "$run"
{ date -u; git rev-parse HEAD; git status --short; uname -a; cat /etc/os-release; id; g++ --version; cmake --version; } > "$run/entorno.txt" 2>&1
if ! cmake -S . -B build > "$run/configure.log" 2>&1 || ! cmake --build build > "$run/build.log" 2>&1; then
  echo 'BLOCKED: compilación no completada' | tee "$run/resumen.txt"
  exit 1
fi
ctest --test-dir build --output-on-failure --no-tests=error | tee "$run/ctest.log"
rc=${PIPESTATUS[0]}
echo "CTest exit=$rc; revisar casos individuales, no equivale a aceptación" | tee "$run/resumen.txt"
exit "$rc"
