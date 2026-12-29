# CyberComp database version

Rivendell tracks Fred's schema in `VERSION.DB`. CyberComp tracks its own
schema in `CYBERCOMP_VERSION.DB`. Each table has one row and one schema number.
This release leaves Fred's version at 377 and sets CyberComp's version to 3.

`rddbmgr --modify` applies CyberComp migrations in order. Migration 1 creates
and validates scheduler rotation storage. Migration 2 creates and validates
timed PAD storage. Migration 3 creates `CYBERCOMP_AIRPLAY` for the automatic
segue fade in milliseconds, keyed by station. A station with no row uses
1500 ms. RDAdmin stores the value on save and sends an `AIRPLAY_CONF`
notification identifying the edited host. RDAirPlay reads the value at
startup and refreshes its cache for notifications addressed to its host.
The next automatic segue uses the updated value.
Run `rddbmgr --modify` before launching the updated
applications. No existing logs or cut markers are rewritten.

The command records each number only after its migration
succeeds. Running it again validates the tables without changing their data.
Future CyberComp database changes take the next CyberComp number; they do not
consume Fred's next upstream schema number.

The scheduler rotation table also has a per-service `FORMAT_VERSION` for its
JSON payload. That field is separate from both database schema numbers.
Backups must include `CYBERCOMP_VERSION` and all three CyberComp data tables.
