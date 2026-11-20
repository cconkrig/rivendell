# CyberComp database versions

CyberComp database changes use `CYBERCOMP_SCHEMA` instead of Rivendell's
`VERSION.DB`. The table has `COMPONENT` as its primary key and an unsigned
`VERSION`. Fred's schema remains at 377 in this release, leaving his next
upstream number available.

`rddbmgr --modify` creates and validates the registry and runs each component's
migration. It currently records `scheduler_rotation` version 1 and `timed_pad`
version 1. Repeating the command preserves the data. A component version newer
than this build understands stops migration with an error. Future CyberComp
database changes should add an idempotent component migration and record its
version only after that migration succeeds.

The scheduler rotation table also has a per-service `FORMAT_VERSION`. That
describes its JSON state format; `CYBERCOMP_SCHEMA.VERSION` tracks the database
migration. Backups must include the registry and both CyberComp data tables.
