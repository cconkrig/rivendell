#include "rdtimedpadstore.h"
#include <QSqlError>
#include "rddb.h"
#include "rdescape_string.h"

bool RDTimedPadStore::load(const QString &cut,QString *text,bool *enabled,QString *error)
{
  text->clear();
  *enabled=false;
  RDSqlQuery q("select `TIMED_PAD`,`TIMED_PAD_ENABLED` from `CUTS` where "
               "`CUT_NAME`='"+RDEscapeString(cut)+"'");
  if(!q.first()) {
    *error=q.isActive()?QString("Cut not found."):q.lastError().text();
    return false;
  }
  *text=q.value(0).toString();
  *enabled=q.value(1).toString()=="Y";
  return true;
}

bool RDTimedPadStore::save(const QString &cut,const QString &text,bool enabled,QString *error)
{
  RDSqlQuery existing("select `LENGTH` from `CUTS` where `CUT_NAME`='"+
                       RDEscapeString(cut)+"'");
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
  RDSqlQuery q("update `CUTS` set `TIMED_PAD`='"+RDEscapeString(parsed.text())+
               "',`TIMED_PAD_ENABLED`='"+(enabled?"Y":"N")+"' where `CUT_NAME`='"+
               RDEscapeString(cut)+"'");
  if(!q.isActive()) {
    *error=q.lastError().text();
    return false;
  }
  return true;
}
