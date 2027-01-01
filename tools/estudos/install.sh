#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${PREFIX:-${HOME}/.local/opt/estudos-cpp}"

for command in cmake g++; do
    if ! command -v "$command" >/dev/null 2>&1; then
        printf 'Dependência não encontrada: %s\n' "$command" >&2
        exit 1
    fi
done
if ! pkg-config --exists ncursesw sqlite3; then
    printf 'Instale os arquivos de desenvolvimento de ncursesw e SQLite.\n' >&2
    exit 1
fi
if [[ -L "$PREFIX/bin/estudos" ]]; then
    printf 'O destino é um link simbólico: %s/bin/estudos\n' "$PREFIX" >&2
    exit 1
fi

cmake -S "$ROOT" -B "$ROOT/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$ROOT/build" --parallel
cmake --install "$ROOT/build"

printf 'Instalado em %s/bin/estudos.\n' "$PREFIX"
printf 'Os comandos estudos/estudar são instalados pelos wrappers do seu shell.\n'
