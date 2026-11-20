#!/bin/sh
# Create a disposable database copy and run scheduler_generation_test.
set -eu
if [ "$#" -lt 2 ]; then
  exit 77
fi
socket=$1
source_database=$2
fixture_database=${3:-rivendell_test_scheduler_generation}
case "$source_database" in *[!A-Za-z0-9_]*|'') exit 2;; esac
case "$fixture_database" in *[!A-Za-z0-9_]*|'') exit 2;; esac
case "$fixture_database" in rivendell_test_*) ;; *) exit 2;; esac
if [ "$fixture_database" = "$source_database" ]; then
  exit 2
fi
mysql() {
  mariadb --protocol=socket --socket="$socket" -uroot "$@"
}
mysql -e "show tables from \`$source_database\`" >/dev/null
mysql -e "create database \`$fixture_database\`"
mysqldump --protocol=socket --socket="$socket" -uroot "$source_database" | mysql "$fixture_database"
MYSQL_UNIX_PORT="$socket" ../utils/rddbmgr/rddbmgr --modify \
  --mysql-hostname=localhost --mysql-loginname=root --mysql-password= \
  --mysql-database="$fixture_database"
exec ./scheduler_generation_test --socket="$socket" --database="$fixture_database"
