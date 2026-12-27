#!/bin/sh
python=$1
cache=$2
launcher_count=$3
shift 3
for arg do
    case "$arg" in
        */core/src/sqlite/mg_sqlite3.c|core/src/sqlite/mg_sqlite3.c)
            while [ "$launcher_count" -gt 0 ]; do
                shift
                launcher_count=$((launcher_count - 1))
            done
            exec "$python" "$cache" sqlite "$@"
            ;;
    esac
done
exec "$@"
