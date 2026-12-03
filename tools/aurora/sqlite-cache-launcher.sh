#!/bin/sh
python=$1
cache=$2
shift 2
for arg do
    case "$arg" in
        */core/src/sqlite/mg_sqlite3.c|core/src/sqlite/mg_sqlite3.c)
            exec "$python" "$cache" sqlite "$@"
            ;;
    esac
done
exec "$@"
