// rdschedrotationstore.cpp
//
// Persist scheduler rotation state while the caller holds its service lock.
//
//   (C) Copyright 2026
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License version 2 as
// published by the Free Software Foundation.

#include <QSqlError>
#include <QRegularExpression>

#include "rddb.h"
#include "rdescape_string.h"
#include "rdschedrotationstore.h"

namespace {
const char kTableName[]="RDX_9F3A2D71_SCHED_ROTATION";
const unsigned kFormatVersion=1;

void SetError(QString *err_msg,const QString &text)
{
  if(err_msg!=NULL) {
    *err_msg=text;
  }
}

bool ServiceNameCollation(QString *collation,QString *err_msg)
{
  RDSqlQuery *q=new RDSqlQuery(
    "select `COLLATION_NAME` from `information_schema`.`COLUMNS` where "
    "`TABLE_SCHEMA`=database() and `TABLE_NAME`='SERVICES' and "
    "`COLUMN_NAME`='NAME'",false);
  if(!q->isActive()) {
    SetError(err_msg,"unable to read SERVICES.NAME collation: "+
             q->lastError().text());
    delete q;
    return false;
  }
  if(!q->first()) {
    SetError(err_msg,"unable to find SERVICES.NAME collation");
    delete q;
    return false;
  }
  *collation=q->value(0).toString();
  delete q;
  if(!collation->toLower().startsWith("utf8mb4_")) {
    SetError(err_msg,"SERVICES.NAME must use an utf8mb4 collation");
    return false;
  }
  return true;
}

bool QueryFailure(RDSqlQuery *q,QString *err_msg,const QString &action)
{
  if(q->isActive()) {
    return false;
  }
  SetError(err_msg,action+": "+q->lastError().text());
  return true;
}

bool SchedulerEngine(QString *engine,QString *err_msg)
{
  RDSqlQuery q("select `ENGINE` from `information_schema`.`TABLES` where "
               "`TABLE_SCHEMA`=database() and `TABLE_NAME`='STACK_LINES'",false);
  if(!q.isActive()||!q.first()) {
    SetError(err_msg,"unable to read scheduler history storage engine: "+q.lastError().text());
    return false;
  }
  *engine=q.value(0).toString();
  if(!QRegularExpression("^[A-Za-z0-9_]+$").match(*engine).hasMatch()) {
    SetError(err_msg,"unexpected scheduler history storage engine");
    return false;
  }
  return true;
}
}

bool RDSchedRotationStore::createTable(QString *err_msg)
{
  QString collation;
  QString engine;
  if(!ServiceNameCollation(&collation,err_msg)||!SchedulerEngine(&engine,err_msg)) {
    return false;
  }

  const QString sql=QString("create table if not exists `%1` (").
    arg(kTableName)+
    "`SERVICE_NAME` varchar(10) character set utf8mb4 collate "+collation+
    " not null primary key,"+
    "`FORMAT_VERSION` int unsigned not null default 1,"+
    "`STATE_JSON` longtext not null) engine="+engine+" default charset=utf8mb4 "+
    "collate="+collation;
  RDSqlQuery *q=new RDSqlQuery(sql,false);
  if(QueryFailure(q,err_msg,"unable to create scheduler rotation state table")) {
    delete q;
    return false;
  }
  delete q;

  return validateTable(err_msg);
}

bool RDSchedRotationStore::validateTable(QString *err_msg)
{
  QString engine;
  if(!SchedulerEngine(&engine,err_msg)) return false;
  RDSqlQuery *q=new RDSqlQuery(
    QString("select `ENGINE` from `information_schema`.`TABLES` where ")+
    "`TABLE_SCHEMA`=database() and `TABLE_NAME`='"+kTableName+"'",false);
  if(QueryFailure(q,err_msg,"unable to inspect scheduler rotation state table")) {
    delete q;
    return false;
  }
  if(!q->first()) {
    SetError(err_msg,QString("scheduler rotation state table `%1` is missing; ").
             arg(kTableName)+"run rddbmgr --modify");
    delete q;
    return false;
  }
  const bool engine_ok=q->value(0).toString().compare(engine,
                                                        Qt::CaseInsensitive)==0;
  delete q;
  if(!engine_ok) {
    SetError(err_msg,QString("scheduler rotation state table `%1` must match STACK_LINES storage engine %2").
             arg(kTableName,engine));
    return false;
  }

  QString collation;
  if(!ServiceNameCollation(&collation,err_msg)) {
    return false;
  }

  q=new RDSqlQuery(QString("select `COLUMN_NAME`,`DATA_TYPE`,")+
                    "`COLUMN_TYPE`,`IS_NULLABLE`,`COLUMN_DEFAULT`,"
                    "`CHARACTER_SET_NAME`,`COLLATION_NAME`,"
                    "`CHARACTER_MAXIMUM_LENGTH`,`ORDINAL_POSITION` from "
                    "`information_schema`.`COLUMNS` where "
                    "`TABLE_SCHEMA`=database() and `TABLE_NAME`='"+
                    kTableName+"' order by `ORDINAL_POSITION`",false);
  if(QueryFailure(q,err_msg,"unable to inspect scheduler rotation state columns")) {
    delete q;
    return false;
  }

  int field_count=0;
  bool columns_ok=true;
  while(q->next()) {
    const int position=q->value(8).toInt();
    const QString name=q->value(0).toString();
    const QString data_type=q->value(1).toString().toLower();
    const QString column_type=q->value(2).toString().toLower();
    const QString nullable=q->value(3).toString().toUpper();
    const QString charset=q->value(5).toString().toLower();
    const QString field_collation=q->value(6).toString();
    const int length=q->value(7).toInt();

    if((position==1)&&
       (name=="SERVICE_NAME")&&(data_type=="varchar")&&(length==10)&&
       (nullable=="NO")&&(charset=="utf8mb4")&&
       (field_collation==collation)) {
    }
    else if((position==2)&&
            (name=="FORMAT_VERSION")&&(data_type=="int")&&
            column_type.contains("unsigned")&&(nullable=="NO")&&
            (q->value(4).toString()==QString::number(kFormatVersion))) {
    }
    else if((position==3)&&
            (name=="STATE_JSON")&&(data_type=="longtext")&&
            (nullable=="NO")&&(charset=="utf8mb4")&&
            (field_collation==collation)) {
    }
    else {
      columns_ok=false;
    }
    field_count++;
  }
  delete q;
  if((field_count!=3)||!columns_ok) {
    SetError(err_msg,QString("scheduler rotation state table `%1` has an ").
             arg(kTableName)+"unexpected column definition");
    return false;
  }

  q=new RDSqlQuery(QString("select `INDEX_NAME`,`NON_UNIQUE`,")+
                    "`SEQ_IN_INDEX`,`COLUMN_NAME` from "
                    "`information_schema`.`STATISTICS` where "
                    "`TABLE_SCHEMA`=database() and `TABLE_NAME`='"+
                    kTableName+"' order by `INDEX_NAME`,`SEQ_IN_INDEX`",false);
  if(QueryFailure(q,err_msg,"unable to inspect scheduler rotation state key")) {
    delete q;
    return false;
  }
  int key_count=0;
  bool key_ok=true;
  while(q->next()) {
    if((q->value(0).toString()!="PRIMARY")||(q->value(1).toInt()!=0)||
       (q->value(2).toInt()!=1)||(q->value(3).toString()!="SERVICE_NAME")) {
      key_ok=false;
    }
    key_count++;
  }
  delete q;
  if((key_count!=1)||!key_ok) {
    SetError(err_msg,QString("scheduler rotation state table `%1` must have ").
             arg(kTableName)+"only a primary key on SERVICE_NAME");
    return false;
  }

  return true;
}

bool RDSchedRotationStore::read(const QString &service_name,QByteArray *state,
                                bool *exists,QString *err_msg)
{
  if((state==NULL)||(exists==NULL)) {
    SetError(err_msg,"scheduler rotation state read requires state and exists outputs");
    return false;
  }
  state->clear();
  *exists=false;
  if(!validateTable(err_msg)) {
    return false;
  }

  const QString sql=QString("select `FORMAT_VERSION`,`STATE_JSON` from `%1` ").
    arg(kTableName)+"where `SERVICE_NAME`='"+
    RDEscapeString(service_name)+"'";
  RDSqlQuery *q=new RDSqlQuery(sql,false);
  if(QueryFailure(q,err_msg,"unable to read scheduler rotation state")) {
    delete q;
    return false;
  }
  if(q->first()) {
    *exists=true;
    if(q->value(0).toUInt()!=kFormatVersion) {
      SetError(err_msg,QString("unsupported scheduler rotation state format %1 for service %2").
               arg(q->value(0).toString()).arg(service_name));
      delete q;
      return false;
    }
    *state=q->value(1).toString().toUtf8();
  }
  delete q;
  return true;
}

bool RDSchedRotationStore::write(const QString &service_name,
                                 QByteArray state,QString *err_msg)
{
  const QString escaped_service=RDEscapeString(service_name);
  RDSqlQuery *q=new RDSqlQuery(QString("select `FORMAT_VERSION` from `%1` ").
                                 arg(kTableName)+"where `SERVICE_NAME`='"+
                                 escaped_service+"'",false);
  if(QueryFailure(q,err_msg,"unable to validate scheduler rotation state format")) {
    delete q;
    return false;
  }
  if(q->first()&&(q->value(0).toUInt()!=kFormatVersion)) {
    SetError(err_msg,QString("unsupported scheduler rotation state format %1 for service %2").
             arg(q->value(0).toString()).arg(service_name));
    delete q;
    return false;
  }
  delete q;

  const QString sql=QString("insert into `%1` ").arg(kTableName)+
    "(`SERVICE_NAME`,`FORMAT_VERSION`,`STATE_JSON`) values ('"+
    escaped_service+"',"+QString::number(kFormatVersion)+",'"+
    RDEscapeString(QString::fromUtf8(state))+"') on duplicate key update "+
    "`STATE_JSON`=values(`STATE_JSON`)";
  q=new RDSqlQuery(sql,false);
  if(QueryFailure(q,err_msg,"unable to write scheduler rotation state")) {
    delete q;
    return false;
  }
  delete q;
  return true;
}
