#!/usr/bin/env bash
set -euo pipefail

sock=/root/.cache/rivendell-log-generation-validation/run/mysql.sock
db=rivendell_test_playback
export MYSQL_UNIX_PORT="$sock"

mariadb -uroot --socket="$sock" -N -e "use $db; select CUT_NAME from CUTS where LENGTH>1000 limit 12;"
