// rdschedgeneration.cpp
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.
//
//   This program is distributed in the hope that it will be useful,
//   but WITHOUT ANY WARRANTY; without even the implied warranty of
//   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//   GNU General Public License for more details.

#include <climits>

#include <QObject>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>

#include "rddb.h"
#include "rdescape_string.h"
#include "rdlog_line.h"
#include "rdschedgeneration.h"
#include "rdschedrotationstore.h"

bool RDSchedGeneration::test_seed_set=false;
unsigned RDSchedGeneration::test_seed=0;

RDSchedulerServiceLock::RDSchedulerServiceLock(const QString &service_name,QString *err_msg)
  : lock_name("RDScheduler:"+service_name),locked(false)
{
  RDSqlQuery *q=new RDSqlQuery(QString("select GET_LOCK('")+RDEscapeString(lock_name)+"',0)",false);
  if(!q->isActive()) {
    if(err_msg!=NULL) *err_msg=q->lastError().text();
  }
  else if(q->first()&&!q->value(0).isNull()&&q->value(0).toInt()==1) {
    locked=true;
  }
  else if(err_msg!=NULL) {
    *err_msg=QObject::tr("Could not acquire scheduler lock for service ")+service_name;
  }
  delete q;
}

RDSchedulerServiceLock::~RDSchedulerServiceLock()
{
  if(locked) {
    RDSqlQuery *q=new RDSqlQuery(QString("select RELEASE_LOCK('")+
                                 RDEscapeString(lock_name)+"')",false);
    delete q;
  }
}

bool RDSchedulerServiceLock::isLocked() const { return locked; }

bool RDSchedulerServiceLock::protects(const QString &service_name) const
{
  return lock_name=="RDScheduler:"+service_name;
}

bool RDSchedulerServiceLock::isStillHeld(QString *err_msg) const
{
  if(!locked) return false;
  RDSqlQuery *q=new RDSqlQuery(QString("select IS_USED_LOCK('")+
                               RDEscapeString(lock_name)+"')=CONNECTION_ID()",false);
  bool ret=q->first()&&q->value(0).toInt()==1;
  delete q;
  if(!ret&&err_msg!=NULL) *err_msg=QObject::tr("Scheduler advisory lock was lost for service ")+lock_name.mid(12);
  return ret;
}

RDSchedGeneration::RDSchedGeneration(const QString &svc_name,RDSchedulerServiceLock *service_lock)
  : service_name(svc_name),next_stack_id(1),ready(true),
    rng(test_seed_set ? test_seed : QRandomGenerator::global()->generate()),
    lock(service_lock)
{
  loadHistory();
  if(ready) loadRotation();
}

void RDSchedGeneration::loadHistory()
{
  QHash<unsigned,int> positions;
  QString sql=QString("select `ID`,`SCHED_STACK_ID`,`CART`,`ARTIST`,`TITLE` from `STACK_LINES` where `SERVICE_NAME`='")+RDEscapeString(service_name)+"' order by `SCHED_STACK_ID`,`ID`";
  RDSqlQuery *q=new RDSqlQuery(sql,false);
  if(!q->isActive()) { ready=false; load_error=q->lastError().text(); }
  while(q->next()) {
    History row; row.id=q->value(0).toUInt(); row.stack_id=q->value(1).toInt(); row.cart=q->value(2).toUInt(); row.artist=q->value(3).toString().toLower().replace(" ",""); row.title=q->value(4).toString().toLower().replace(" ","");
    positions.insert(row.id,service_history.size()); service_history.push_back(row);
    if(row.stack_id>=next_stack_id) next_stack_id=row.stack_id+1;
    last_scheduled[row.cart]=row.stack_id;
  }
  delete q;
  if(positions.isEmpty()) return;
  sql=QString("select `STACK_SCHED_CODES`.`STACK_LINES_ID`,`SCHED_CODE` from `STACK_SCHED_CODES` inner join `STACK_LINES` on `STACK_SCHED_CODES`.`STACK_LINES_ID`=`STACK_LINES`.`ID` where `STACK_LINES`.`SERVICE_NAME`='")+RDEscapeString(service_name)+"'";
  q=new RDSqlQuery(sql,false);
  if(!q->isActive()) { ready=false; load_error=q->lastError().text(); }
  while(q->next()) if(positions.contains(q->value(0).toUInt())) service_history[positions.value(q->value(0).toUInt())].codes.push_back(q->value(1).toString().trimmed().toUpper());
  delete q;
}

const QList<RDSchedGeneration::Cart> &RDSchedGeneration::carts(const QString &group_name)
{
  if(group_carts.contains(group_name)) return group_carts[group_name];
  QList<Cart> rows; QHash<unsigned,int> positions;
  QString sql=QString("select `NUMBER`,`ARTIST`,`TITLE` from `CART` where `GROUP_NAME`='")+RDEscapeString(group_name)+"' order by `NUMBER`";
  RDSqlQuery *q=new RDSqlQuery(sql,false);
  if(!q->isActive()) { ready=false; load_error=q->lastError().text(); }
  while(q->next()) { Cart row; row.number=q->value(0).toUInt(); row.artist=q->value(1).toString(); row.title=q->value(2).toString(); positions.insert(row.number,rows.size()); rows.push_back(row); }
  delete q;
  if(!positions.isEmpty()) {
    sql="select `CART_NUMBER`,`SCHED_CODE` from `CART_SCHED_CODES` where `CART_NUMBER` in (";
    QList<unsigned> numbers=positions.keys(); for(int i=0;i<numbers.size();i++) sql+=QString::number(numbers.at(i))+",";
    q=new RDSqlQuery(sql.left(sql.size()-1)+")",false);
    if(!q->isActive()) { ready=false; load_error=q->lastError().text(); }
    while(q->next()) rows[positions.value(q->value(0).toUInt())].codes.push_back(q->value(1).toString().trimmed().toUpper());
    delete q;
  }
  group_carts.insert(group_name,rows); return group_carts[group_name];
}

const QList<RDSchedGeneration::Rule> &RDSchedGeneration::rules(const QString &clock_name)
{
  if(clock_rules.contains(clock_name)) return clock_rules[clock_name];
  QList<Rule> rows;
  RDSqlQuery *q=new RDSqlQuery(
    QString("select `CODE`,`MAX_ROW`,`MIN_WAIT`,`NOT_AFTER`,`OR_AFTER`,"
            "`OR_AFTER_II`,`NOT_AFTER_VOICE_TRACK` from `RULE_LINES` "
            "where `CLOCK_NAME`='%1'").arg(RDEscapeString(clock_name)),false);
  if(!q->isActive()) { ready=false; load_error=q->lastError().text(); }
  while(q->next()) {
    Rule row;
    row.code=q->value(0).toString().trimmed().toUpper();
    row.max_row=q->value(1).toInt();
    row.min_wait=q->value(2).toInt();
    row.not_after=q->value(3).toString().trimmed().toUpper();
    row.or_after=q->value(4).toString().trimmed().toUpper();
    row.or_after_ii=q->value(5).toString().trimmed().toUpper();
    row.not_after_voice_track=q->value(6).toInt()!=0;
    rows.push_back(row);
  }
  delete q; clock_rules.insert(clock_name,rows); return clock_rules[clock_name];
}

const QList<RDSchedGeneration::History> &RDSchedGeneration::history() const { return service_history; }
QList<RDSchedGeneration::History> RDSchedGeneration::separationHistory(
  const QSet<unsigned> &members,int window) const
{
  QList<History> recent;
  if(window<=0||members.isEmpty()) {
    return recent;
  }
  for(int i=service_history.size()-1;i>=0;i--) {
    const History &row=service_history.at(i);
    if(members.contains(row.cart)) {
      recent.push_back(row);
      if(recent.size()==window) {
        break;
      }
    }
  }
  return recent;
}


bool RDSchedGeneration::isReady(QString *err_msg) const { if(!ready&&err_msg!=NULL) *err_msg=load_error; return ready; }
int RDSchedGeneration::nextStackId() const { return next_stack_id; }

int RDSchedGeneration::nextHistoryPosition() const
{
  return airdate.isValid() ? service_history.size()+1 : next_stack_id;
}


bool RDSchedGeneration::useAirdate(const QDate &date,const QString &logname,
                                  const QMap<QDate,QString> &prior_logs,
                                  QString *err_msg)
{
  if(!canWrite(err_msg)) {
    return false;
  }
  airdate=date;
  dated_log=logname;
  QStringList names;
  for(const QString &name : prior_logs) {
    names << "'"+RDEscapeString(name)+"'";
  }

  QHash<QString,QList<History> > history_by_log;
  QHash<unsigned,QStringList> codes;
  if(!names.isEmpty()) {
    RDSqlQuery rows(QString("select L.`LOG_NAME`,L.`ID`,C.`NUMBER`,"
                            "C.`ARTIST`,C.`TITLE` from `LOG_LINES` L "
                            "join `CART` C on C.`NUMBER`=L.`CART_NUMBER` "
                            "where L.`LOG_NAME` in (%1) and L.`SOURCE`=%2 "
                            "and L.`LINK_ID`=-1 "
                            "and L.`TYPE` in (%3,%4) "
                            "order by L.`LOG_NAME`,L.`COUNT`,L.`ID`").
                    arg(names.join(",")).arg(RDLogLine::Music).
                    arg(RDLogLine::Cart).arg(RDLogLine::Macro),false);
    if(!rows.isActive()) {
      *err_msg=QObject::tr("Unable to read saved scheduler selections: %1").
        arg(rows.lastError().text());
      return false;
    }
    while(rows.next()) {
      History row={rows.value(1).toUInt(),rows.value(2).toUInt(),0,
                   rows.value(3).toString().toLower().remove(' '),
                   rows.value(4).toString().toLower().remove(' '),{}};
      history_by_log[rows.value(0).toString()].push_back(row);
    }
    RDSqlQuery code_rows("select `CART_NUMBER`,`SCHED_CODE` "
                         "from `CART_SCHED_CODES`",false);
    if(!code_rows.isActive()) {
      *err_msg=QObject::tr("Unable to read scheduled cart codes: %1").
        arg(code_rows.lastError().text());
      return false;
    }
    while(code_rows.next()) {
      codes[code_rows.value(0).toUInt()] <<
        code_rows.value(1).toString().trimmed().toUpper();
    }
  }

  service_history.clear();
  last_scheduled.clear();
  QString last_log;
  for(const QString &name : prior_logs) {
    for(History row : history_by_log.value(name)) {
      row.stack_id=nextHistoryPosition();
      row.codes=codes.value(row.cart);
      service_history.push_back(row);
      dated_history_carts.push_back(row.cart);
      last_scheduled[row.cart]=row.stack_id;
      last_log=name;
    }
  }
  if(service_history.isEmpty()||last_log!=completed_log||
     service_history.last().id!=completed_line) {
    // The persistent bag may reflect a later log. Rebuild each pool on first
    // use from the saved selections before this airdate.
    rotation=RDSchedRotation();
    rotation.setLastSequence(next_stack_id-1);
  }
  completed_log.clear();
  completed_line=0;
  return true;
}


bool RDSchedGeneration::finishAirdate(const QString &published_log,
                                     QString *err_msg)
{
  if(!canWrite(err_msg)) {
    return false;
  }
  const QString log_sql=QString(" where `LOG_NAME`='%1' and `SOURCE`=%2").
    arg(RDEscapeString(dated_log)).arg(RDLogLine::Music);
  RDSqlQuery q("select `ID` from `LOG_LINES`"+log_sql+
               " order by `COUNT` desc,`ID` desc limit 1",false);
  if(!q.isActive()) {
    *err_msg=QObject::tr("Unable to identify the completed scheduler log: %1").
      arg(q.lastError().text());
    return false;
  }
  const QString sql=QString("update `LOGS` set `SCHEDULER_AIRDATE`='%1' "
                            "where `NAME`='%2' and `SERVICE`='%3'").
    arg(airdate.toString(Qt::ISODate)).arg(RDEscapeString(dated_log)).
    arg(RDEscapeString(service_name));
  if(!applyNoReconnect(sql,err_msg)) {
    return false;
  }
  if(q.first()) {
    completed_log=published_log;
    completed_line=q.value(0).toUInt();
  }
  return checkpoint(err_msg);
}


void RDSchedGeneration::ruleBroken() { rule_breaks++; }
void RDSchedGeneration::rotationReused() { rotation_reuses++; }
void RDSchedGeneration::slotUnfilled() { unfilled_slots++; }

QString RDSchedGeneration::reportTotals() const
{
  if(rule_breaks==0&&rotation_reuses==0&&unfilled_slots==0) {
    return QString();
  }
  return QObject::tr("\nScheduler totals\nRule breaks: %1\n"
                     "Rotation reuse notices: %2\nUnfilled slots: %3\n").
    arg(rule_breaks).arg(rotation_reuses).arg(unfilled_slots);
}

void RDSchedGeneration::loadRotation()
{
  QByteArray state;
  bool exists=false;
  if(!RDSchedRotationStore::read(service_name,&state,&exists,&load_error)) {
    ready=false;
    return;
  }
  if(!exists) {
    rotation.setLastSequence(next_stack_id-1);
    return;
  }
  if(!rotation.restore(state,&load_error)) {
    ready=false;
    return;
  }
  if(rotation.lastSequence()>next_stack_id-1) {
    ready=false;
    load_error=QObject::tr("Shuffle state is ahead of scheduler history; restore matching database state.");
    return;
  }
  // A history insert can survive a failed checkpoint because the upstream
  // tables are MyISAM. Preparation saved the bag before that insert, so replay
  // consumes the recorded selection without starting another round.
  const int checkpoint_sequence=rotation.lastSequence();
  if(checkpoint_sequence==next_stack_id-1) {
    const QJsonObject checkpoint=QJsonDocument::fromJson(state).object();
    completed_log=checkpoint.value("completed_log").toString();
    completed_line=checkpoint.value("completed_line").toDouble();
  }
  for(int i=0;i<service_history.size();i++) {
    const History &row=service_history.at(i);
    if(row.stack_id>checkpoint_sequence) {
      if(row.stack_id!=rotation.lastSequence()+1) {
        ready=false;
        load_error=QObject::tr("Scheduler history has a gap or duplicate sequence after the shuffle checkpoint; refusing to reset the rotation.");
        return;
      }
      rotation.consume(row.cart);
      rotation.setLastSequence(row.stack_id);
    }
  }
}

bool RDSchedGeneration::saveRotation(const RDSchedRotation &state,QString *err_msg)
{
  if(!canWrite(err_msg)) return false;
  QByteArray json=state.serialize();
  if(!completed_log.isEmpty()) {
    QJsonObject metadata=QJsonDocument::fromJson(json).object();
    metadata.insert("completed_log",completed_log);
    metadata.insert("completed_line",double(completed_line));
    json=QJsonDocument(metadata).toJson(QJsonDocument::Compact);
  }
  if(RDSchedRotationStore::write(service_name,json,err_msg)) {
    return true;
  }
  ready=false;
  load_error=err_msg==NULL ? QObject::tr("Could not save scheduler shuffle state") : *err_msg;
  return false;
}

QString RDSchedGeneration::cartLabel(unsigned number) const
{
  QString label=QString::asprintf("%06u",number);
  for(const QList<Cart> &group : group_carts) {
    for(const Cart &cart : group) {
      if(cart.number==number) {
        if(!cart.artist.isEmpty()) {
          label+=" "+cart.artist+" -";
        }
        return label+" "+cart.title;
      }
    }
  }
  return label;
}


QList<unsigned> RDSchedGeneration::waiting(const QString &pool_key) const
{
  return rotation.waiting(pool_key);
}


unsigned RDSchedGeneration::selectCart(const QString &pool_key,
                                      const QList<unsigned> &members,
                                      const QList<unsigned> &eligible,
                                      bool *reused,QString *err_msg,
                                      const RDSchedRotation::Constraints
                                      *limits)
{
  if(!canWrite(err_msg)) return 0;
  if(airdate.isValid()) {
    rotation.replayPool(pool_key,members,dated_history_carts);
  }
  unsigned cart=rotation.select(pool_key,members,eligible,last_scheduled,
                                &rng,reused,limits);
  // Persist round creation/membership changes before touching MyISAM rows.
  // Merely preparing a selection must never consume that cart.
  if(cart!=0&&!saveRotation(rotation,err_msg)) return 0;
  return cart;
}

bool RDSchedGeneration::record(unsigned cart,const QString &artist,const QString &title,const QStringList &codes,QString *err_msg)
{
  RDSchedRotation next_rotation=rotation;
  next_rotation.consume(cart);
  next_rotation.setLastSequence(next_stack_id);
  completed_log.clear();
  completed_line=0;
  if(!saveRotation(next_rotation,err_msg)) return false;
  rotation=next_rotation;
  History row={0,cart,nextHistoryPosition(),artist,title,codes};
  next_stack_id++;
  service_history.push_back(row);
  last_scheduled[cart]=row.stack_id;
  if(airdate.isValid()) {
    dated_history_carts.push_back(cart);
  }
  return true;
}
void RDSchedGeneration::setTestSeed(unsigned seed) { test_seed_set=true; test_seed=seed; }
void RDSchedGeneration::clearTestSeed() { test_seed_set=false; }

bool RDSchedGeneration::prepareService(const QString &service_name,
                                       RDSchedulerServiceLock *service_lock,
                                       QString *err_msg)
{
  RDSchedGeneration generation(service_name,service_lock);
  return generation.isReady(err_msg)&&generation.checkpoint(err_msg);
}

bool RDSchedGeneration::checkpoint(QString *err_msg)
{
  return saveRotation(rotation,err_msg);
}

bool RDSchedGeneration::cleanupPartialWrite(unsigned log_line_id,
                                            unsigned stack_line_id,
                                            QString *err_msg) const
{
  QString lock_error;
  if(!canWrite(&lock_error)) {
    if(err_msg!=NULL) {
      *err_msg=QObject::tr("scheduler lock lost; rows are uncertain: "
                           "LOG_LINES.ID=%1, STACK_LINES.ID=%2: %3").
        arg(log_line_id).arg(stack_line_id).arg(lock_error);
    }
    return false;
  }

  QString sql;
  QString query_error;
  if(stack_line_id>0) {
    if(!canWrite(&lock_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("scheduler lock lost before history cleanup; "
                             "remaining known IDs: LOG_LINES.ID=%1, "
                             "STACK_LINES.ID=%2: %3").
        arg(log_line_id).arg(stack_line_id).arg(lock_error);
      }
      return false;
    }
    sql=QString("delete from `STACK_LINES` where `ID`=%1 and `SERVICE_NAME`='%2'").
      arg(stack_line_id).arg(RDEscapeString(service_name));
    if(!applyNoReconnect(sql,&query_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("could not delete STACK_LINES.ID=%1; child "
                             "codes were preserved: LOG_LINES.ID=%2, "
                             "STACK_LINES.ID=%1: %3").
          arg(stack_line_id).arg(log_line_id).arg(query_error);
      }
      return false;
    }

    if(!canWrite(&lock_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("scheduler lock lost after deleting "
                             "STACK_LINES.ID=%2; child codes may remain and "
                             "LOG_LINES.ID=%1 is still present: %3").
        arg(log_line_id).arg(stack_line_id).arg(lock_error);
      }
      return false;
    }
    RDSqlQuery *q=new RDSqlQuery(QString("select `ID` from `STACK_LINES` where ")+
                                 QString("`ID`=%1").arg(stack_line_id),false);
    if(!q->isActive()) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("could not verify deletion of STACK_LINES.ID=%1; "
                             "child codes may remain and LOG_LINES.ID=%2 is "
                             "still present: %3").
          arg(stack_line_id).arg(log_line_id).arg(q->lastError().text());
      }
      delete q;
      return false;
    }
    bool parent_exists=q->first();
    delete q;
    if(parent_exists) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("STACK_LINES.ID=%1 survived cleanup; child codes "
                             "were preserved and LOG_LINES.ID=%2 is still present").
          arg(stack_line_id).arg(log_line_id);
      }
      return false;
    }
    if(!canWrite(&lock_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("scheduler lock lost after deleting "
                             "STACK_LINES.ID=%2; child codes may remain and "
                             "LOG_LINES.ID=%1 is still present: %3").
          arg(log_line_id).arg(stack_line_id).arg(lock_error);
      }
      return false;
    }
    sql=QString("delete from `STACK_SCHED_CODES` where `STACK_LINES_ID`=%1").
      arg(stack_line_id);
    if(!applyNoReconnect(sql,&query_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("STACK_LINES.ID=%1 was deleted but child codes may "
                             "remain; LOG_LINES.ID=%2 is still present: %3").
          arg(stack_line_id).arg(log_line_id).arg(query_error);
      }
      return false;
    }
  }

  if(log_line_id>0) {
    if(!canWrite(&lock_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("scheduler lock lost before log cleanup; "
                             "remaining known ID: LOG_LINES.ID=%1; "
                             "STACK_LINES.ID=%2 was deleted: %3").
          arg(log_line_id).arg(stack_line_id).arg(lock_error);
      }
      return false;
    }
    sql=QString("delete from `LOG_LINES` where `ID`=%1").arg(log_line_id);
    if(!applyNoReconnect(sql,&query_error)) {
      if(err_msg!=NULL) {
        *err_msg=QObject::tr("could not delete LOG_LINES.ID=%1; surviving "
                             "rows are uncertain: STACK_LINES.ID=%2: %3").
          arg(log_line_id).arg(stack_line_id).arg(query_error);
      }
      return false;
    }
  }
  return true;
}

bool RDSchedGeneration::canWrite(QString *err_msg) const
{
  if(!ready) {
    if(err_msg!=NULL) *err_msg=load_error;
    return false;
  }
  if((lock==NULL)||!lock->protects(service_name)) {
    if(err_msg!=NULL) *err_msg=QObject::tr("Scheduler generation has no matching service advisory lock");
    return false;
  }
  return lock->isStillHeld(err_msg);
}

bool RDSchedGeneration::applyNoReconnect(const QString &sql,QString *err_msg)
{
  RDSqlQuery *q=new RDSqlQuery(sql,false);
  bool ret=q->isActive();
  if(!ret&&err_msg!=NULL) *err_msg="sql error: "+q->lastError().text()+" query: "+sql;
  delete q;
  return ret;
}

unsigned RDSchedGeneration::insertNoReconnect(const QString &sql,bool *ok,QString *err_msg)
{
  RDSqlQuery *q=new RDSqlQuery(sql,false);
  *ok=q->isActive();
  if(!*ok&&err_msg!=NULL) *err_msg="sql error: "+q->lastError().text()+" query: "+sql;
  unsigned ret=q->lastInsertId().toUInt();
  delete q;
  return ret;
}
