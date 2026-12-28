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
#include <rdschedrotationstore.h>

#include "rddbmgr.h"

namespace {
bool MigrateTimedPad(QString *err_msg)
{
  const QString sql="create table if not exists `CYBERCOMP_TIMED_PAD` ("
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
  return true;
}


bool EnsureSchedulerColumn(const QString &table,const QString &name,
                           const QString &type,const QString &definition,
                           QString *err_msg)
{
  RDSqlQuery column(QString("select `DATA_TYPE` from "
                           "`information_schema`.`COLUMNS` where "
                           "`TABLE_SCHEMA`=database() and `TABLE_NAME`='%1' "
                           "and `COLUMN_NAME`='%2'").arg(table,name),false);
  if(!column.isActive()) {
    *err_msg="unable to inspect "+table+"."+name+": "+
      column.lastError().text();
    return false;
  }
  if(!column.first()) {
    return RDSqlQuery::apply(QString("alter table `%1` add `%2` %3 %4").
                             arg(table,name,type,definition),err_msg);
  }
  if(column.value(0).toString()!=type) {
    *err_msg="invalid scheduler column "+table+"."+name;
    return false;
  }
  return true;
}
}

bool MainObject::MigrateCyberComp(QString *err_msg)
{
  const QString sql="create table if not exists `CYBERCOMP_VERSION` ("
    "`DB` int not null primary key) engine=InnoDB";
  if(!RDSqlQuery::apply(sql,err_msg)) {
    return false;
  }

  RDSqlQuery version("select `DB` from `CYBERCOMP_VERSION`",false);
  if(!version.isActive()) {
    *err_msg="unable to read CyberComp schema: "+version.lastError().text();
    return false;
  }
  int current=0;
  if(version.first()) {
    current=version.value(0).toInt();
    if(version.next()) {
      *err_msg="CyberComp version table has multiple rows";
      return false;
    }
  }
  if(current<0||current>3) {
    *err_msg="unsupported CyberComp schema version";
    return false;
  }

  if(!RDSchedRotationStore::createTable(err_msg)) {
    return false;
  }
  if(!EnsureSchedulerColumn("LOGS","SCHEDULER_AIRDATE","date",
                            "null default null",err_msg)||
     !EnsureSchedulerColumn("RULE_LINES","NOT_AFTER_VOICE_TRACK","tinyint",
                            "not null default 0",err_msg)) {
    return false;
  }
  if(current==0) {
    if(!RDSqlQuery::apply("insert into `CYBERCOMP_VERSION` set `DB`=1",
                          err_msg)) {
      return false;
    }
    current=1;
  }
  if(!MigrateTimedPad(err_msg)) {
    return false;
  }
  if(current==1) {
    if(!RDSqlQuery::apply("update `CYBERCOMP_VERSION` set `DB`=2 "
                          "where `DB`=1",err_msg)) {
      return false;
    }
    current=2;
  }

  const QString airplay="create table if not exists `CYBERCOMP_AIRPLAY` ("
    "`STATION` char(64) not null primary key,"
    "`AUTO_SEGUE_FADE` int not null default 1500) "
    "engine=InnoDB default charset=utf8mb4";
  if(!RDSqlQuery::apply(airplay,err_msg)) {
    return false;
  }
  RDSqlQuery columns("select `STATION`,`AUTO_SEGUE_FADE` "
                     "from `CYBERCOMP_AIRPLAY` limit 0",false);
  if(!columns.isActive()) {
    *err_msg="invalid CyberComp airplay table: "+columns.lastError().text();
    return false;
  }
  if(current==2) {
    return RDSqlQuery::apply("update `CYBERCOMP_VERSION` set `DB`=3 "
                             "where `DB`=2",err_msg);
  }
  return true;
}
