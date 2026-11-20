// cybercomp.cpp
//
// CyberComp database additions independent of Rivendell schema numbers.
//
//   (C) Copyright 2026 CyberComp
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License version 2 as
// published by the Free Software Foundation.

#include <QSqlError>

#include <rddb.h>

#include "rddbmgr.h"

bool MainObject::MigrateCyberComp(QString *err_msg)
{
  QString sql="create table if not exists `CYBERCOMP_SCHEMA` ("
    "`COMPONENT` varchar(32) not null primary key,"
    "`VERSION` int unsigned not null) engine=InnoDB";
  if(!RDSqlQuery::apply(sql,err_msg)) {
    return false;
  }

  RDSqlQuery version("select `VERSION` from `CYBERCOMP_SCHEMA` where "
                     "`COMPONENT`='timed_pad'",false);
  if(!version.isActive()) {
    *err_msg="unable to read CyberComp schema: "+version.lastError().text();
    return false;
  }
  if(version.first()&&version.value(0).toUInt()>1) {
    *err_msg="unsupported CyberComp timed PAD schema";
    return false;
  }

  sql="create table if not exists `CYBERCOMP_TIMED_PAD` ("
    "`CUT_NAME` char(12) not null primary key,"
    "`TIMED_PAD` mediumtext null,"
    "`TIMED_PAD_ENABLED` enum('N','Y') not null default 'N') "
    "engine=InnoDB default charset=utf8mb4";
  if(!RDSqlQuery::apply(sql,err_msg)) {
    return false;
  }
  RDSqlQuery columns("select `CUT_NAME`,`TIMED_PAD`,"
                     "`TIMED_PAD_ENABLED` from `CYBERCOMP_TIMED_PAD` "
                     "limit 0",false);
  if(!columns.isActive()) {
    *err_msg="invalid CyberComp timed PAD table: "+
      columns.lastError().text();
    return false;
  }

  sql="insert into `CYBERCOMP_SCHEMA` set "
    "`COMPONENT`='timed_pad',`VERSION`=1 "
    "on duplicate key update `VERSION`=1";
  return RDSqlQuery::apply(sql,err_msg);
}
