// rdschedhistoryretention.cpp
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.

#include <algorithm>
#include <climits>
#include <QSqlError>

#include "rdapplication.h"
#include "rddb.h"
#include "rdescape_string.h"
#include "rdschedhistoryretention.h"
#include "rdschedcartlist.h"

QSet<unsigned> RDSchedHistoryRetention::retainedIds(
  const QList<RDSchedGeneration::History> &rows,
  const QSet<unsigned> &existing_carts,int recent_window,
  const QList<SeparationWindow> &windows)
{
  QSet<unsigned> retained;
  QHash<unsigned,RDSchedGeneration::History> latest;
  int newest=-1;
  for(int i=0;i<rows.size();i++) {
    const RDSchedGeneration::History &row=rows.at(i);
    if(row.stack_id>newest) newest=row.stack_id;
    if(existing_carts.contains(row.cart)&&
       (!latest.contains(row.cart)||
        row.stack_id>latest.value(row.cart).stack_id||
        (row.stack_id==latest.value(row.cart).stack_id&&row.id>latest.value(row.cart).id))) {
      latest.insert(row.cart,row);
    }
  }
  for(QHash<unsigned,RDSchedGeneration::History>::const_iterator it=latest.constBegin();it!=latest.constEnd();++it) retained.insert(it.value().id);
  for(int i=0;i<rows.size();i++) if(rows.at(i).stack_id>newest-recent_window) retained.insert(rows.at(i).id);
  if(!windows.isEmpty()) {
    QList<RDSchedGeneration::History> ordered=rows;
    std::sort(ordered.begin(),ordered.end(),
      [](const RDSchedGeneration::History &a,
         const RDSchedGeneration::History &b) {
        return a.stack_id==b.stack_id ? a.id<b.id : a.stack_id<b.stack_id;
      });
    for(const SeparationWindow &window:windows) {
      int remaining=window.length;
      for(int i=ordered.size()-1;i>=0&&remaining>0;i--) {
        if(window.carts.contains(ordered.at(i).cart)) {
          retained.insert(ordered.at(i).id);
          remaining--;
        }
      }
    }
  }
  return retained;
}

QSet<unsigned> RDSchedHistoryRetention::purgeIds(
  const QList<RDSchedGeneration::History> &rows,
  const QSet<unsigned> &existing_carts,int recent_window,
  const QSet<unsigned> &eligible_ids,
  const QList<SeparationWindow> &windows)
{
  const QSet<unsigned> retained=retainedIds(rows,existing_carts,recent_window,
                                          windows);
  QSet<unsigned> purge;
  for(QSet<unsigned>::const_iterator it=eligible_ids.constBegin();
      it!=eligible_ids.constEnd();++it) {
    if(!retained.contains(*it)) purge.insert(*it);
  }
  return purge;
}

bool RDSchedHistoryRetention::purge(QString *err_msg)
{
  if(err_msg!=NULL) err_msg->clear();

  int recent_window=1;
  // Defaults apply only to existing EVENTS rows; without an event, no
  // scheduler invocation needs the artist/title default retention.
  QString sql;
  QString error_text;
  RDSqlQuery *q=new RDSqlQuery("select MAX(`ARTISTSEP`) from `CLOCKS`",false);
  if(!q->isActive()) {
    error_text="PurgeStacks() aborted: could not read CLOCKS.ARTISTSEP: "+
      q->lastError().text();
    rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
    if(err_msg!=NULL) *err_msg=error_text;
    delete q;
    return false;
  }
  if(q->next()&&!q->value(0).isNull()) {
    qlonglong value=q->value(0).toLongLong();
    if(value>INT_MAX) {
      recent_window=INT_MAX;
    }
    else if(value>recent_window) {
      recent_window=value;
    }
  }
  delete q;

  q=new RDSqlQuery("select MAX(case when `ARTIST_SEP`>=-1 and "
                   "`ARTIST_SEP`<=50000 then `ARTIST_SEP` else 15 end) "
                   "from `EVENTS`",false);
  if(!q->isActive()) {
    error_text="PurgeStacks() aborted: could not read EVENTS.ARTIST_SEP: "+
      q->lastError().text();
    rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
    if(err_msg!=NULL) *err_msg=error_text;
    delete q;
    return false;
  }
  if(q->next()&&!q->value(0).isNull()) {
    qlonglong value=q->value(0).toLongLong();
    if(value>INT_MAX) {
      recent_window=INT_MAX;
    }
    else if(value>recent_window) {
      recent_window=value;
    }
  }
  delete q;

  q=new RDSqlQuery("select MAX(greatest(coalesce(`TITLE_SEP`,0),"
                   "case when `TITLE_SEP`>=-1 and `TITLE_SEP`<=50000 "
                   "then `TITLE_SEP` else 100 end)) from `EVENTS`",false);
  if(!q->isActive()) {
    error_text="PurgeStacks() aborted: could not read EVENTS.TITLE_SEP: "+
      q->lastError().text();
    rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
    if(err_msg!=NULL) *err_msg=error_text;
    delete q;
    return false;
  }
  if(q->next()&&!q->value(0).isNull()) {
    qlonglong value=q->value(0).toLongLong();
    if(value>INT_MAX) {
      recent_window=INT_MAX;
    }
    else if(value>recent_window) {
      recent_window=value;
    }
  }
  delete q;

  q=new RDSqlQuery("select MAX(cast(`MAX_ROW` as signed)+"
                   "cast(`MIN_WAIT` as signed)) from `RULE_LINES`",false);
  if(!q->isActive()) {
    error_text="PurgeStacks() aborted: could not read RULE_LINES: "+
      q->lastError().text();
    rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
    if(err_msg!=NULL) *err_msg=error_text;
    delete q;
    return false;
  }
  if(q->next()&&!q->value(0).isNull()) {
    qlonglong value=q->value(0).toLongLong();
    if(value>INT_MAX) {
      recent_window=INT_MAX;
    }
    else if(value>recent_window) {
      recent_window=value;
    }
  }
  delete q;

  // Keep artist history by cart group and title history by event/clock pool.
  // Candidate filters use the same code matcher as log generation.
  auto scopeError=[&](const QString &part) {
    error_text="PurgeStacks() aborted: could not read "+part+": "+
      q->lastError().text();
    rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
    if(err_msg!=NULL) {
      *err_msg=error_text;
    }
    delete q;
    return false;
  };
  QSet<unsigned> existing_carts;
  QHash<QString,QList<unsigned> > categories;
  q=new RDSqlQuery("select `NUMBER`,`GROUP_NAME` from `CART`",false);
  if(!q->isActive()) {
    return scopeError("cart categories");
  }
  while(q->next()) {
    unsigned number=q->value(0).toUInt();
    existing_carts.insert(number);
    categories[q->value(1).toString().trimmed().toUpper()].append(number);
  }
  delete q;
  QHash<unsigned,QStringList> codes;
  q=new RDSqlQuery("select `CART_NUMBER`,`SCHED_CODE` "
                   "from `CART_SCHED_CODES`",false);
  if(!q->isActive()) {
    return scopeError("cart scheduler codes");
  }
  while(q->next()) {
    codes[q->value(0).toUInt()].append(q->value(1).toString());
  }
  delete q;
  QHash<QString,QStringList> exclusions;
  q=new RDSqlQuery("select `CLOCK_NAME`,`CODE` from `RULE_LINES` "
                   "where `MAX_ROW`=0",false);
  if(!q->isActive()) {
    return scopeError("clock code exclusions");
  }
  while(q->next()) {
    exclusions[q->value(0).toString().trimmed().toUpper()].
      append(q->value(1).toString());
  }
  delete q;
  QHash<QString,SeparationWindow> scopes;
  auto retainWindow=[&](QList<unsigned> members,int length) {
    if(length<=0||members.isEmpty()) {
      return;
    }
    std::sort(members.begin(),members.end());
    QString key;
    for(unsigned number:members) {
      key+=QString::number(number)+",";
    }
    if(!scopes.contains(key)) {
      SeparationWindow window;
      window.carts=QSet<unsigned>(members.begin(),members.end());
      window.length=length;
      scopes.insert(key,window);
    }
    else {
      scopes[key].length=qMax(scopes[key].length,length);
    }
  };
  QHash<QString,int> artist_windows;
  q=new RDSqlQuery("select `EVENTS`.`SCHED_GROUP`,`HAVE_CODE`,`HAVE_CODE2`,"
    "case when `TITLE_SEP` between -1 and 50000 then `TITLE_SEP` "
    "else 100 end,case when `ARTIST_SEP` between -1 and 50000 "
    "then `ARTIST_SEP` else 15 end,`CLOCK_LINES`.`CLOCK_NAME` "
    "from `EVENTS` left join `CLOCK_LINES` on "
    "`CLOCK_LINES`.`EVENT_NAME`=`EVENTS`.`NAME`",false);
  if(!q->isActive()) {
    return scopeError("event separation filters");
  }
  while(q->next()) {
    const int title_window=q->value(3).toInt();
    const int artist_window=q->value(4).toInt();
    const QString category=q->value(0).toString().trimmed().toUpper();
    if(artist_window>artist_windows.value(category)) {
      artist_windows.insert(category,artist_window);
    }
    if(title_window<=0) {
      continue;
    }
    RDSchedCartList candidates;
    for(unsigned number:categories.value(category)) {
      candidates.insertItem(number,0,0,QString(),QString(),
                            codes.value(number));
    }
    QStringList required;
    for(int column=1;column<=2;column++) {
      const QString code=q->value(column).toString();
      if(!code.isEmpty()) {
        required.append(code);
      }
    }
    candidates.retainWithCodes(required);
    for(const QString &code:exclusions.value(
          q->value(5).toString().trimmed().toUpper())) {
      candidates.removeWithCode(code);
    }
    retainWindow(candidates.cartNumbers(),title_window);
  }
  delete q;
  for(auto it=artist_windows.constBegin();it!=artist_windows.constEnd();++it) {
    retainWindow(categories.value(it.key()),it.value());
  }
  const QList<SeparationWindow> windows=scopes.values();

  QStringList services;
  q=new RDSqlQuery("select `NAME` from `SERVICES`",false);
  if(!q->isActive()) {
    error_text="PurgeStacks() aborted: could not load services: "+
      q->lastError().text();
    rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
    if(err_msg!=NULL) *err_msg=error_text;
    delete q;
    return false;
  }
  while(q->next()) {
    services.push_back(q->value(0).toString());
  }
  delete q;

  for(int i=0;i<services.size();i++) {
    const QString service_name=services.at(i);
    QString lock_error;
    RDSchedulerServiceLock lock(service_name,&lock_error);
    if(!lock.isLocked()) {
      error_text=QString("PurgeStacks() skipped locked service %1: %2").
        arg(service_name).arg(lock_error);
      rda->syslog(LOG_WARNING,"%s",error_text.toUtf8().constData());
      if(err_msg!=NULL) *err_msg=error_text;
      continue;
    }
    if(!lock.isStillHeld(&lock_error)) {
      error_text=QString("PurgeStacks() aborted for service %1: %2").
        arg(service_name).arg(lock_error);
      rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
      if(err_msg!=NULL) *err_msg=error_text;
      return false;
    }

    sql=QString("select `ID`,`SCHED_STACK_ID`,`CART`,`ARTIST`,`TITLE` "
                "from `STACK_LINES` where `SERVICE_NAME`='%1' "
                "order by `SCHED_STACK_ID`,`ID`").
      arg(RDEscapeString(service_name));
    q=new RDSqlQuery(sql,false);
    if(!q->isActive()) {
      error_text=QString("PurgeStacks() aborted for service %1: "
                         "could not read history: %2").
        arg(service_name).arg(q->lastError().text());
      rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
      if(err_msg!=NULL) *err_msg=error_text;
      delete q;
      return false;
    }

    QList<RDSchedGeneration::History> rows;
    int newest_stack_id=-1;
    while(q->next()) {
      RDSchedGeneration::History row;
      row.id=q->value(0).toUInt();
      row.stack_id=q->value(1).toInt();
      row.cart=q->value(2).toUInt();
      row.artist=q->value(3).toString().toLower().replace(" ","");
      row.title=q->value(4).toString().toLower().replace(" ","");
      rows.push_back(row);
      if(row.stack_id>newest_stack_id) {
        newest_stack_id=row.stack_id;
      }
    }
    delete q;

    QSet<unsigned> eligible_ids;
    if(newest_stack_id>recent_window) {
      const int oldest_kept_stack_id=newest_stack_id-recent_window;
      for(int j=0;j<rows.size();j++) {
        if(rows.at(j).stack_id<=oldest_kept_stack_id) {
          eligible_ids.insert(rows.at(j).id);
        }
      }
    }

    const QSet<unsigned> purge_ids=RDSchedHistoryRetention::purgeIds(
      rows,existing_carts,recent_window,eligible_ids,windows);
    const QList<unsigned> ids=purge_ids.values();
    for(int first=0;first<ids.size();first+=500) {
      QString id_list;
      const int end=qMin(first+500,ids.size());
      for(int j=first;j<end;j++) {
        id_list+=QString::number(ids.at(j))+",";
      }
      id_list.chop(1);

      if(!lock.isStillHeld(&lock_error)) {
        error_text=QString("PurgeStacks() aborted for service %1; "
                           "candidate IDs %2 are uncertain: %3").
          arg(service_name).arg(id_list).arg(lock_error);
        rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
        if(err_msg!=NULL) *err_msg=error_text;
        return false;
      }
      sql=QString("delete from `STACK_LINES` where `SERVICE_NAME`='%1' and "
                  "`ID` in (%2)").
        arg(RDEscapeString(service_name)).arg(id_list);
      if(!RDSchedGeneration::applyNoReconnect(sql,&lock_error)) {
        error_text=QString("PurgeStacks() aborted for service %1; "
                           "candidate IDs %2 may remain and child codes were "
                           "preserved: %3").
          arg(service_name).arg(id_list).arg(lock_error);
        rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
        if(err_msg!=NULL) *err_msg=error_text;
        return false;
      }

      if(!lock.isStillHeld(&lock_error)) {
        error_text=QString("PurgeStacks() aborted for service %1 after "
                           "parent cleanup; child codes may remain for "
                           "candidate IDs %2: %3").
          arg(service_name).arg(id_list).arg(lock_error);
        rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
        if(err_msg!=NULL) *err_msg=error_text;
        return false;
      }
      q=new RDSqlQuery(QString("select `ID` from `STACK_LINES` where ")+
                        QString("`ID` in (%1)").arg(id_list),false);
      if(!q->isActive()) {
        error_text=QString("PurgeStacks() aborted for service %1; could not "
                           "confirm parent deletions for candidate IDs %2, so "
                           "child codes were preserved: %3").
          arg(service_name).arg(id_list).arg(q->lastError().text());
        rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
        if(err_msg!=NULL) *err_msg=error_text;
        delete q;
        return false;
      }
      QSet<unsigned> surviving_ids;
      while(q->next()) surviving_ids.insert(q->value(0).toUInt());
      delete q;

      QString removed_id_list;
      for(int j=first;j<end;j++) {
        if(!surviving_ids.contains(ids.at(j))) {
          removed_id_list+=QString::number(ids.at(j))+",";
        }
      }
      if(!removed_id_list.isEmpty()) {
        removed_id_list.chop(1);
        if(!lock.isStillHeld(&lock_error)) {
          error_text=QString("PurgeStacks() aborted for service %1 after "
                             "confirmed parent deletion; child codes may remain "
                             "for IDs %2: %3").
            arg(service_name).arg(removed_id_list).arg(lock_error);
          rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
          if(err_msg!=NULL) *err_msg=error_text;
          return false;
        }
        sql=QString("delete from `STACK_SCHED_CODES` where `STACK_LINES_ID` in (%1)").
          arg(removed_id_list);
        if(!RDSchedGeneration::applyNoReconnect(sql,&lock_error)) {
          error_text=QString("PurgeStacks() aborted for service %1; parent rows "
                             "were deleted but child codes may remain for IDs %2: %3").
            arg(service_name).arg(removed_id_list).arg(lock_error);
          rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
          if(err_msg!=NULL) *err_msg=error_text;
          return false;
        }
      }
      if(!surviving_ids.isEmpty()) {
        error_text=QString("PurgeStacks() aborted for service %1; parent rows "
                           "survived for candidate IDs %2 and their child codes "
                           "were preserved").arg(service_name).arg(id_list);
        rda->syslog(LOG_ERR,"%s",error_text.toUtf8().constData());
        if(err_msg!=NULL) *err_msg=error_text;
        return false;
      }
    }
  }

  return true;
}
