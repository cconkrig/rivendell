#include "rdtimedpadstore.h"
#include <QSqlError>
#include "rddb.h"
#include "rdescape_string.h"

bool RDTimedPadStore::load(const QString &cut,QString *text,bool *enabled,
                           QString *error)
{
  text->clear();
  *enabled=false;
  RDSqlQuery q("select `CYBERCOMP_TIMED_PAD`.`TIMED_PAD`,"
               "`CYBERCOMP_TIMED_PAD`.`TIMED_PAD_ENABLED` from `CUTS` "
               "left join `CYBERCOMP_TIMED_PAD` on "
               "`CUTS`.`CUT_NAME`=`CYBERCOMP_TIMED_PAD`.`CUT_NAME` "
               "where `CUTS`.`CUT_NAME`='"+RDEscapeString(cut)+"'");
  if(!q.first()) {
    *error=q.isActive()?QString("Cut not found."):q.lastError().text();
    return false;
  }
  *text=q.value(0).toString();
  *enabled=q.value(1).toString()=="Y";
  return true;
}

bool RDTimedPadStore::save(const QString &cut,const QString &text,bool enabled,
                           QString *error)
{
  RDSqlQuery existing("select `LENGTH` from `CUTS` where "
                      "`CUT_NAME`='"+RDEscapeString(cut)+"'");
  if(!existing.first()) {
    *error=existing.isActive()?QString("Cut not found."):existing.lastError().text();
    return false;
  }
  RDTimedPad parsed;
  if(!parsed.parse(text,error,existing.value(0).toInt())) {
    return false;
  }
  if(enabled && parsed.entries.isEmpty()) {
    *error="Enter at least one timed PAD entry.";
    return false;
  }
  RDSqlQuery q("insert into `CYBERCOMP_TIMED_PAD` set `CUT_NAME`='"+
               RDEscapeString(cut)+"',`TIMED_PAD`='"+
               RDEscapeString(parsed.text())+"',`TIMED_PAD_ENABLED`='"+
               (enabled?"Y":"N")+"' on duplicate key update "
               "`TIMED_PAD`=values(`TIMED_PAD`),"
               "`TIMED_PAD_ENABLED`=values(`TIMED_PAD_ENABLED`)");
  if(!q.isActive()) {
    *error=q.lastError().text();
    return false;
  }
  return true;
}


bool RDTimedPadStore::copy(const QString &source,const QString &destination,
                           QString *error)
{
  QString text;
  bool enabled=false;
  if(!load(source,&text,&enabled,error)) {
    return false;
  }
  if(text.isEmpty()&&!enabled) {
    return clear(destination,error);
  }
  return save(destination,text,enabled,error);
}


bool RDTimedPadStore::clear(const QString &cut,QString *error)
{
  const QString sql="delete from `CYBERCOMP_TIMED_PAD` where "
    "`CUT_NAME`='"+RDEscapeString(cut)+"'";
  return RDSqlQuery::apply(sql,error);
}
