// rdevent_line.cpp
//
// Abstract a Rivendell Log Manager Event
//
//   (C) Copyright 2002-2022 Fred Gleason <fredg@paravelsystems.com>
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.
//
//   This program is distributed in the hope that it will be useful,
//   but WITHOUT ANY WARRANTY; without even the implied warranty of
//   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//   GNU General Public License for more details.
//
//   You should have received a copy of the GNU General Public
//   License along with this program; if not, write to the Free Software
//   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
//

#include <QObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>

#include "rdapplication.h"
#include "rdconf.h"
#include "rdcart.h"
#include "rddb.h"
#include "rdescape_string.h"
#include "rdevent.h"
#include "rdevent_line.h"
#include "rdeventimportlist.h"
#include "rdschedcartlist.h"
#include "rdschedgeneration.h"

RDEventLine::RDEventLine(RDStation *station)
{
  event_station=station;
  event_preimport_list=new RDEventImportList();
  event_postimport_list=new RDEventImportList();
  clear();
}


QString RDEventLine::name() const
{
  return event_name;
}


void RDEventLine::setName(const QString &name)
{
  event_name=name;
  event_preimport_list->setEventName(event_name);
  event_preimport_list->setType(RDEventImportList::PreImport);
  event_postimport_list->setEventName(event_name);
  event_postimport_list->setType(RDEventImportList::PostImport);
}


int RDEventLine::preposition() const
{
  return event_preposition;
}


void RDEventLine::setPreposition(int offset)
{
  event_preposition=offset;
}


RDLogLine::TimeType RDEventLine::timeType() const
{
  return event_time_type;
}


void RDEventLine::setTimeType(RDLogLine::TimeType type)
{
  event_time_type=type;
}


int RDEventLine::graceTime() const
{
  return event_grace_time;
}


void RDEventLine::setGraceTime(int offset)
{
  event_grace_time=offset;
}


bool RDEventLine::useAutofill() const
{
  return event_use_autofill;
}


void RDEventLine::setUseAutofill(bool state)
{
  event_use_autofill=state;
}


int RDEventLine::autofillSlop() const
{
  return event_autofill_slop;
}


void RDEventLine::setAutofillSlop(int slop)
{
  event_autofill_slop=slop;
}


bool RDEventLine::useTimescale() const
{
  return event_use_timescale;
}


void RDEventLine::setUseTimescale(bool state)
{
  event_use_timescale=state;
}


RDEventLine::ImportSource RDEventLine::importSource() const
{
  return event_import_source;
}


void RDEventLine::setImportSource(RDEventLine::ImportSource src)
{
  event_import_source=src;
}


int RDEventLine::startSlop() const
{
  return event_start_slop;
}


void RDEventLine::setStartSlop(int slop)
{
  event_start_slop=slop;
}


int RDEventLine::endSlop() const
{
  return event_end_slop;
}


void RDEventLine::setEndSlop(int slop)
{
  event_end_slop=slop;
}


RDLogLine::TransType RDEventLine::firstTransType() const
{
  return event_first_transtype;
}


void RDEventLine::setFirstTransType(RDLogLine::TransType trans)
{
  event_first_transtype=trans;
}


RDLogLine::TransType RDEventLine::defaultTransType() const
{
  return event_default_transtype;
}


void RDEventLine::setDefaultTransType(RDLogLine::TransType trans)
{
  event_default_transtype=trans;
}


QColor RDEventLine::color() const
{
  return event_color;
}


void RDEventLine::setColor(const QColor &color)
{
  event_color=color;
}


QString RDEventLine::schedGroup() const
{
  return event_sched_group;
}


void RDEventLine::setSchedGroup(QString str)
{
  event_sched_group=str;
}


QString RDEventLine::HaveCode() const
{
  return event_have_code;
}


void RDEventLine::setHaveCode(QString str)
{
  event_have_code=str;
}

QString RDEventLine::HaveCode2() const
{
  return event_have_code2;
}


void RDEventLine::setHaveCode2(QString str)
{
  event_have_code2=str;
}

unsigned RDEventLine::titleSep() const
{
  return event_title_sep;
}


void RDEventLine::setTitleSep(unsigned titlesep)
{
  event_title_sep=titlesep;
}


QTime RDEventLine::startTime() const
{
  return event_start_time;
}


void RDEventLine::setStartTime(const QTime &time)
{
  event_start_time=time;
}


int RDEventLine::length() const
{
  return event_length;
}


void RDEventLine::setLength(int msecs)
{
  event_length=msecs;
}


void RDEventLine::clear()
{
   event_name="";
   event_preposition=0;
   event_time_type=RDLogLine::Relative;
   event_grace_time=0;
   event_use_autofill=false;
   event_use_timescale=false;
   event_import_source=RDEventLine::None;
   event_start_slop=0;
   event_end_slop=0;
   event_first_transtype=RDLogLine::Segue;
   event_default_transtype=RDLogLine::Segue;
   event_color=QColor();
   event_preimport_list->clear();
   event_postimport_list->clear();
   event_start_time=QTime(0,0,0,0);
   event_length=0;
   event_autofill_slop=-1;
   event_sched_group="";
   event_have_code="";
   event_have_code2="";
   event_artist_sep=15;
   event_title_sep=100;
   event_nested_event="";
   event_using_bypass=false;
}


bool RDEventLine::load()
{
  QString sql=QString("select ")+
    "`PREPOSITION`,"+         // 00
    "`TIME_TYPE`,"+           // 01
    "`GRACE_TIME`,"+          // 02
    "`USE_AUTOFILL`,"+        // 03
    "`USE_TIMESCALE`,"+       // 04
    "`IMPORT_SOURCE`,"+       // 05
    "`START_SLOP`,"+          // 06
    "`END_SLOP`,"+            // 07
    "`FIRST_TRANS_TYPE`,"+    // 08
    "`DEFAULT_TRANS_TYPE`,"+  // 09
    "`COLOR`,"+               // 10
    "`AUTOFILL_SLOP`,"+       // 11
    "`NESTED_EVENT`,"+        // 12
    "`SCHED_GROUP`,"+         // 13
    "`ARTIST_SEP`,"+          // 14
    "`TITLE_SEP`,"+           // 15
    "`HAVE_CODE`,"+           // 16
    "`HAVE_CODE2` "+          // 17
    "from `EVENTS` where "+
    "`NAME`='"+RDEscapeString(event_name)+"'";
  RDSqlQuery *q=new RDSqlQuery(sql);
  if(!q->first()) {
    fprintf(stderr,"RDEventLine::load() EVENT NOT FOUND: %s\n",
	    event_name.toUtf8().constData());
    delete q;
    return false;
  }
  event_preposition=q->value(0).toInt();
  event_time_type=(RDLogLine::TimeType)q->value(1).toInt();
  event_grace_time=q->value(2).toInt();
  event_use_autofill=RDBool(q->value(3).toString());
  event_use_timescale=RDBool(q->value(4).toString());
  event_import_source=(RDEventLine::ImportSource)q->value(5).toInt();
  event_start_slop=q->value(6).toInt();
  event_end_slop=q->value(7).toInt();
  event_first_transtype=(RDLogLine::TransType)q->value(8).toInt();
  event_default_transtype=(RDLogLine::TransType)q->value(9).toInt();
  if(q->value(10).isNull()) {
    event_color=QColor();
  }
  else {
    event_color=QColor(q->value(10).toString());
  }
  event_autofill_slop=q->value(11).toInt();
  event_nested_event=q->value(12).toString();
  event_sched_group=q->value(13).toString();
  event_artist_sep=q->value(14).toInt();
  event_title_sep=q->value(15).toInt();
  event_have_code=q->value(16).toString();
  event_have_code2=q->value(17).toString();
  delete q;

  event_preimport_list->load();
  event_postimport_list->load();

  event_using_bypass=false;

  return true;
}


bool RDEventLine::loadBypass()
{
  //
  // Internal read-only event for processing inline traffic imports
  //
  event_preposition=0;
  event_time_type=RDLogLine::Relative;
  event_grace_time=0;
  event_use_autofill=false;
  event_use_timescale=false;
  event_import_source=RDEventLine::Traffic;
  event_start_slop=0;
  event_end_slop=0;
  event_first_transtype=RDLogLine::Play;
  event_default_transtype=RDLogLine::Play;
  event_color=QColor();
  event_preimport_list->clear();
  event_postimport_list->clear();
  event_start_time=QTime(0,0,0,0);
  event_length=0;
  event_autofill_slop=-1;
  event_sched_group="";
  event_have_code="";
  event_have_code2="";
  event_artist_sep=15;
  event_title_sep=100;
  event_nested_event="";

  event_using_bypass=true;

  return true;
}


bool RDEventLine::save(RDConfig *config)
{
  if(event_using_bypass) {
    return false;
  }

  QString sql=QString("select `NAME` from `EVENTS` where ")+
    "`NAME`='"+RDEscapeString(event_name)+"'";
  RDSqlQuery *q=new RDSqlQuery(sql);
  if(q->first()) {
    sql=QString("update `EVENTS` set ")+
      QString::asprintf("`PREPOSITION`=%d,",event_preposition)+
      QString::asprintf("`TIME_TYPE`=%d,",event_time_type)+
      QString::asprintf("`GRACE_TIME`=%d,",event_grace_time)+
      "`USE_AUTOFILL`='"+RDYesNo(event_use_autofill)+"`,"+
      "`USE_TIMESCALE`='"+RDYesNo(event_use_timescale)+"',"+
      QString::asprintf("`IMPORT_SOURCE`=%d,",event_import_source)+
      QString::asprintf("`START_SLOP`=%d,",event_start_slop)+
      QString::asprintf("`END_SLOP'=%d,",event_end_slop)+
      QString::asprintf("`FIRST_TRANS_TYPE`=%d,",event_first_transtype)+
      QString::asprintf("`DEFAULT_TRANS_TYPE`=%d,",event_default_transtype)+
      "`COLOR`='"+RDEscapeString(event_color.name())+"'"+
      QString::asprintf("`AUTOFILL_SLOP`=%d,",event_autofill_slop)+
      "`NESTED_EVENT`='"+RDEscapeString(event_nested_event)+"',"+
      "`SCHED_GROUP`='"+RDEscapeString(event_sched_group)+"',"+
      QString::asprintf("`ARTIST_SEP`=%d,",event_artist_sep)+
      QString::asprintf("`TITLE_SEP`=%d,",event_title_sep)+
      "`HAVE_CODE`='"+RDEscapeString(event_have_code)+"',"+
      "`HAVE_CODE2`='"+RDEscapeString(event_have_code2)+"' "+
      "where `NAME`='"+RDEscapeString(event_name)+"'";
  }
  else {
    sql=QString("insert into `EVENTS` set ")+
      "`NAME`='"+RDEscapeString(event_name)+"',"+
      QString::asprintf("`PREPOSITION`=%d,",event_preposition)+
      QString::asprintf("`TIME_TYPE`=%d,",event_time_type)+
      QString::asprintf("`GRACE_TIME`=%d,",event_grace_time)+
      "`USE_AUTOFILL`='"+RDYesNo(event_use_autofill)+"',"+
      "`USE_TIMESCALE`='"+RDYesNo(event_use_timescale)+"',"+
      QString::asprintf("`IMPORT_SOURCE`=%d,",event_import_source)+
      QString::asprintf("`START_SLOP`=%d,",event_start_slop)+
      QString::asprintf("`END_SLOP`=%d,",event_end_slop)+
      QString::asprintf("`FIRST_TRANS_TYPE`=%d,",event_first_transtype)+
      QString::asprintf("`DEFAULT_TRANS_TYPE`=%d,",event_default_transtype)+
      "`COLOR`='"+RDEscapeString(event_color.name())+"',"+
      QString::asprintf("`AUTOFILL_SLOP`=%d,",event_autofill_slop)+
      "`SCHED_GROUP`='"+RDEscapeString(event_sched_group)+"' where "+
      "`NAME`='"+RDEscapeString(event_name)+"'";
  }
  delete q;
  q=new RDSqlQuery(sql);
  if(!q->isActive()) {
    delete q;
    return false;
  }
  delete q;
  event_preimport_list->save();
  event_postimport_list->save();
  return true;
}


bool RDEventLine::generateLog(const QString &logname,const QString &svcname,
			      const QString &clockname,QString *report,
			      RDSchedGeneration *generation,const QDate &airdate)
{
  QString sql;
  RDSqlQuery *q;
  QTime fill_start_time;
  QString import_table;
  __RDEventLine_GeneratorState *state=new __RDEventLine_GeneratorState();
  state->airdate=airdate;
  state->start_time=event_start_time;
  state->length=0;
  state->count=0;
  state->trans_type=event_first_transtype;
  state->time_type=event_time_type;
  state->link_type=RDLogLine::MusicLink;
  state->grace_time=event_grace_time;
  state->link_id=0;

  //
  // Get Current Count and Link ID
  //
  sql=QString("select `COUNT` from `LOG_LINES` where ")+
    "`LOG_NAME`='"+RDEscapeString(logname)+"' "+
    "order by `COUNT` desc";
  q=new RDSqlQuery(sql,false);
  if(!q->isActive()) {
    *report+=QObject::tr("Unable to read the draft log positions.")+"\n";
    delete q;
    delete state;
    return false;
  }
  if(q->first()) {
    state->count=q->value(0).toInt()+1;
  }
  delete q;

  sql=QString("select `LINK_ID` from `LOG_LINES` where ")+
    "`LOG_NAME`='"+RDEscapeString(logname)+"' && "+
    "`LINK_ID`>=0 "+
    "order by `LINK_ID` desc";
  q=new RDSqlQuery(sql,false);
  if(!q->isActive()) {
    *report+=QObject::tr("Unable to read the draft log links.")+"\n";
    delete q;
    delete state;
    return false;
  }
  if(q->first()) {
    state->link_id=q->value(0).toInt()+1;
  }
  delete q;

  //
  // Override Default Parameters if Preposition Set
  //
  if(event_preposition>=0) {
    state->time_type=RDLogLine::Hard;
    state->grace_time=-1;
    if(QTime(0,0,0).msecsTo(state->start_time)>event_preposition) {
      state->start_time=state->start_time.addMSecs(-event_preposition);
    }
    else {
      state->start_time=QTime();
    }
  }

  //
  // Pre-Import Carts
  //
  state->length=0;
  for(int i=0;i<event_preimport_list->size()-1;i++) {
    RDEventImportItem *i_item=event_preimport_list->item(i);
    sql=QString("insert into `LOG_LINES` set ")+
      "`LOG_NAME`='"+RDEscapeString(logname)+"',"+
      QString::asprintf("`LINE_ID`=%d,",state->count)+
      QString::asprintf("`COUNT`=%d,",state->count)+
      QString::asprintf("`TYPE`=%d,",i_item->eventType())+
      QString::asprintf("`SOURCE`=%d,",RDLogLine::Template)+
      QString::asprintf("`START_TIME`=%d,",QTime(0,0,0).msecsTo(state->start_time))+
      QString::asprintf("`GRACE_TIME`=%d,",state->grace_time)+
      QString::asprintf("`CART_NUMBER`=%u,",i_item->cartNumber())+
      QString::asprintf("`TIME_TYPE`=%d,",state->time_type)+
      QString::asprintf("`TRANS_TYPE`=%d,",i_item->transType())+
      "`COMMENT`='"+RDEscapeString(i_item->markerComment())+"',"+
      QString::asprintf("`EVENT_LENGTH`=%d",event_length);
    if(!RDSchedGeneration::applyNoReconnect(sql)) {
      *report+=QObject::tr("Unable to add a template event: %1.").
        arg(event_name)+"\n";
      delete state;
      return false;
    }
    state->count++;
    state->trans_type=event_default_transtype;
    state->time_type=RDLogLine::Relative;
    state->grace_time=-1;

    state->length+=GetLength(i_item->cartNumber());
  }

  //
  // Import Links
  //
  if(event_import_source==RDEventLine::Traffic || event_import_source==RDEventLine::Music) {
    switch(event_import_source) {
    case RDEventLine::Traffic:
      state->link_type=RDLogLine::TrafficLink;
      break;
	  
    case RDEventLine::Music:
      state->link_type=RDLogLine::MusicLink;
      break;
	  
    default:
      break;
    }
    QTime end_start_time=event_start_time.addMSecs(event_length);

    sql=QString("insert into `LOG_LINES` set ")+
      "`LOG_NAME`='"+RDEscapeString(logname)+"',"+
      QString::asprintf("`LINE_ID`=%d,",state->count)+
      QString::asprintf("`COUNT`=%d,",state->count)+
      QString::asprintf("`TYPE`=%d,",state->link_type)+
      QString::asprintf("`SOURCE`=%d,",RDLogLine::Template)+
      QString::asprintf("`START_TIME`=%d,",QTime(0,0,0).msecsTo(state->start_time))+
      QString::asprintf("`GRACE_TIME`=%d,",state->grace_time)+
      QString::asprintf("`TIME_TYPE`=%d,",state->time_type)+
      QString::asprintf("`TRANS_TYPE`=%d,",state->trans_type)+
      "`LINK_EVENT_NAME`='"+RDEscapeString(event_name)+"',"+
      QString::asprintf("`LINK_START_TIME`=%d,",
			QTime(0,0,0).msecsTo(event_start_time))+
      QString::asprintf("`LINK_LENGTH`=%d,",
			event_start_time.msecsTo(end_start_time))+
      QString::asprintf("`LINK_ID`=%d,",state->link_id)+
      QString::asprintf("`LINK_START_SLOP`=%d,",event_start_slop)+
      QString::asprintf("`LINK_END_SLOP`=%d,",event_end_slop)+
      QString::asprintf("`EVENT_LENGTH`=%d",event_length);
    if(!RDSchedGeneration::applyNoReconnect(sql)) {
      *report+=QObject::tr("Unable to add an import link: %1.").
        arg(event_name)+"\n";
      delete state;
      return false;
    }
    state->count++;
    state->start_time=state->start_time.addMSecs(event_length);
    state->trans_type=event_default_transtype;
    state->time_type=RDLogLine::Relative;
    state->grace_time=-1;
  }

  //
  // Music Scheduler 
  //
  if(event_import_source == RDEventLine::Scheduler) {
    if(!GenerateMusicSchedEvent(state,logname,svcname,clockname,report,generation)) {
      delete state;
      return false;
    }
  }

  //
  // Post-Import Carts
  //
  for(int i=0;i<event_postimport_list->size()-1;i++) {
    RDEventImportItem *i_item=event_postimport_list->item(i);
    sql=QString("insert into `LOG_LINES` set ")+
      "`LOG_NAME`='"+RDEscapeString(logname)+"',"+
      QString::asprintf("`LINE_ID`=%d,",state->count)+
      QString::asprintf("`COUNT`=%d,",state->count)+
      QString::asprintf("`TYPE`=%d,",i_item->eventType())+
      QString::asprintf("`SOURCE`=%d,",RDLogLine::Template)+
      QString::asprintf("`START_TIME`=%d,",QTime(0,0,0).msecsTo(state->start_time))+
      QString::asprintf("`GRACE_TIME`=%d,",state->grace_time)+
      QString::asprintf("`CART_NUMBER`=%u,",i_item->cartNumber())+
      QString::asprintf("`TIME_TYPE`=%d,",state->time_type)+
      QString::asprintf("`TRANS_TYPE`=%d,",i_item->transType())+
      "`COMMENT`='"+RDEscapeString(i_item->markerComment())+"',"+
      QString::asprintf("`EVENT_LENGTH`=%d",event_length);
    if(!RDSchedGeneration::applyNoReconnect(sql)) {
      *report+=QObject::tr("Unable to add a template event: %1.").
        arg(event_name)+"\n";
      delete state;
      return false;
    }
    state->count++;
    state->start_time=state->start_time.addMSecs(GetLength(i_item->cartNumber()));
    state->time_type=RDLogLine::Relative;
    state->trans_type=event_default_transtype;
    state->grace_time=-1;
  }

  delete state;

  return true;
}


void RDEventLine::linkLog(RDLogModel *e,RDLog *log,const QString &svcname,
			  RDLogLine *link_logline,const QString &track_str,
			  const QString &label_cart,const QString &track_cart,
			  QString *errors)
{
  QString sql;
  RDSqlQuery *q;
  RDSqlQuery *q1;
  RDLogLine *logline=NULL;
  RDLog::Source log_src=RDLog::SourceMusic;

  //
  // Initial Import Parameters
  //
  RDLogLine::Source event_src=RDLogLine::Manual;
  switch(event_import_source) {
  case RDEventLine::Music:
    event_src=RDLogLine::Music;
    log_src=RDLog::SourceMusic;
    break;

  case RDEventLine::Traffic:
    event_src=RDLogLine::Traffic;
    log_src=RDLog::SourceTraffic;
    break;

  case RDEventLine::Scheduler:
  case RDEventLine::None:
    break;
  }
  RDLogLine::TimeType time_type=link_logline->timeType();
  RDLogLine::TransType trans_type=link_logline->transType();
  int grace_time=link_logline->graceTime();
  QTime time=link_logline->startTime(RDLogLine::Logged);

  //
  // Get slop factors for inline traffic breaks
  //
  int inline_start_slop=0;
  int inline_end_slop=0;
  if(event_import_source==RDEventLine::Music) {
    sql=QString("select ")+
      "`NESTED_EVENT` "+  // 00
      "from `EVENTS` where "+
      "`NAME`='"+RDEscapeString(event_name)+"'";
    q=new RDSqlQuery(sql);
    if(q->first()) {
      if(!q->value(0).toString().trimmed().isEmpty()) {
	sql=QString("select ")+
	  "`START_SLOP`,"+  // 00
	  "`END_SLOP` "+    // 01
	  "from `EVENTS` where "+
	  "`NAME`='"+RDEscapeString(q->value(0).toString().trimmed())+"'";
	q1=new RDSqlQuery(sql);
	if(q1->first()) {
	  inline_start_slop=q1->value(0).toInt();
	  inline_end_slop=q1->value(1).toInt();
	}
	delete q1;
      }
    }
    delete q;
  }

  //
  // Insert Parent Link
  //
  if(log->includeImportMarkers(log_src)) {
    e->insert(e->lineCount(),1);
    logline=new RDLogLine();
    *logline=*link_logline;
    logline->setId(e->nextId());
    *(e->logLine(e->lineCount()-1))=*logline;
    delete logline;
    logline=NULL;

    //
    // Clear Leading Event Values
    //
    time_type=RDLogLine::Relative;
    trans_type=event_default_transtype;
    grace_time=-1;
  }
  else {
    //
    // Propagate Leading Event Values to Next Event
    //
    time_type=link_logline->timeType();
    trans_type=link_logline->transType();
    grace_time=link_logline->graceTime();
  }

  //
  // Calculate Event Time Boundaries
  //
  int start_start_hour=link_logline->linkStartTime().hour();
  int start_start_secs=60000*link_logline->linkStartTime().minute()+
    1000*link_logline->linkStartTime().second();
  int end_start_secs=start_start_secs+link_logline->linkLength();

  //
  // Apply Slop Factors
  //
  if(start_start_hour==link_logline->linkStartTime().
     addMSecs(-link_logline->linkStartSlop()).hour()) {
    start_start_secs-=link_logline->linkStartSlop();
  }
  else {
    start_start_secs=0;  // So we don't slop over into the previous hour
  }
  end_start_secs+=link_logline->linkEndSlop();

  //
  // Load Matching Events and Insert into Log
  //
  sql=QString("select ")+
    "`CART_NUMBER`,"+     // 00
    "`START_SECS`,"+      // 01
    "`LENGTH`,"+          // 02
    "`EXT_DATA`,"+        // 03
    "`EXT_EVENT_ID`,"+    // 04
    "`EXT_ANNC_TYPE`,"+   // 05
    "`EXT_CART_NAME`,"+   // 06
    "`TITLE`,"+           // 07
    "`TYPE`,"+            // 08
    "`LINK_START_TIME`,"+ // 09
    "`LINK_LENGTH` "+     // 10
    "from `IMPORTER_LINES` where "+
    "`STATION_NAME`='"+RDEscapeString(event_station->name())+"' && "+
    QString::asprintf("`PROCESS_ID`=%u && ",getpid())+
    QString::asprintf("(`START_HOUR`=%d)&&",start_start_hour)+
    QString::asprintf("(`START_SECS`>=%d)&&",start_start_secs/1000)+
    QString::asprintf("(`START_SECS`<=%d)&&",end_start_secs/1000)+
    "(`EVENT_USED`='N') order by `LINE_ID`";
  q=new RDSqlQuery(sql);
  while(q->next()) {
    int length=GetLength(q->value(0).toUInt(),q->value(2).toInt());

    //
    // Inline Traffic Break
    //
    if(q->value(8).toUInt()==RDLogLine::TrafficLink) {
      if((!event_nested_event.isEmpty()&&(event_nested_event!=event_name))) {
	e->insert(e->lineCount(),1);
	logline=e->logLine(e->lineCount()-1);
	logline->setId(e->nextId());
	logline->setStartTime(RDLogLine::Logged,time);
	logline->setType(RDLogLine::TrafficLink);
	logline->setSource(event_src);
	logline->setEventLength(event_length);
	logline->setLinkEventName(event_nested_event);
	logline->setLinkStartTime(q->value(9).toTime());
	logline->setLinkLength(q->value(10).toInt());
	logline->setLinkStartSlop(inline_start_slop);
	logline->setLinkEndSlop(inline_end_slop);
	logline->setLinkId(link_logline->linkId());
	logline->setLinkEmbedded(true);
      }
    }

    //
    // Voicetrack Marker
    //
    if(q->value(8).toUInt()==RDLogLine::Track) {
      e->insert(e->lineCount(),1);
      logline=e->logLine(e->lineCount()-1);
      logline->setId(e->nextId());
      logline->setStartTime(RDLogLine::Logged,time);
      logline->setType(RDLogLine::Track);
      logline->setSource(event_src);
      logline->setMarkerComment(q->value(7).toString());
      logline->setEventLength(event_length);
      logline->setLinkEventName(event_name);
      logline->setLinkStartTime(link_logline->linkStartTime());
      logline->setLinkLength(link_logline->linkLength());
      logline->setLinkStartSlop(link_logline->linkStartSlop());
      logline->setLinkEndSlop(link_logline->linkEndSlop());
      logline->setLinkId(link_logline->linkId());
      logline->setLinkEmbedded(true);
    }

    //
    // Label/Note Cart
    //
    if(q->value(8).toUInt()==RDLogLine::Marker) {
      e->insert(e->lineCount(),1);
      logline=e->logLine(e->lineCount()-1);
      logline->setId(e->nextId());
      logline->setStartTime(RDLogLine::Logged,time);
      logline->setType(RDLogLine::Marker);
      logline->setSource(event_src);
      logline->setMarkerComment(q->value(7).toString());
      logline->setEventLength(event_length);
      logline->setLinkEventName(event_name);
      logline->setLinkStartTime(link_logline->linkStartTime());
      logline->setLinkLength(link_logline->linkLength());
      logline->setLinkStartSlop(link_logline->linkStartSlop());
      logline->setLinkEndSlop(link_logline->linkEndSlop());
      logline->setLinkId(link_logline->linkId());
      logline->setLinkEmbedded(true);
    }

    //
    // Cart
    //
    if(q->value(8).toUInt()==RDLogLine::Cart) {
      e->insert(e->lineCount(),1);
      logline=e->logLine(e->lineCount()-1);
      logline->setId(e->nextId());
      logline->setSource(event_src);
      logline->
	setStartTime(RDLogLine::Logged,
		     QTime(start_start_hour,0,0).addSecs(q->value(1).toInt()));
      logline->setType(RDLogLine::Cart);
      logline->setCartNumber(q->value(0).toUInt());
      logline->setExtStartTime(QTime(0,0,0).addSecs(3600*start_start_hour+
					       q->value(1).toInt()));
      logline->setExtLength(q->value(2).toInt());
      logline->setExtData(q->value(3).toString().trimmed());
      logline->setExtEventId(q->value(4).toString().trimmed());
      logline->setExtAnncType(q->value(5).toString().trimmed());
      logline->setExtCartName(q->value(6).toString().trimmed());
      logline->setEventLength(event_length);
      logline->setLinkEventName(event_name);
      logline->setLinkStartTime(link_logline->linkStartTime());
      logline->setLinkLength(link_logline->linkLength());
      logline->setLinkStartSlop(link_logline->linkStartSlop());
      logline->setLinkEndSlop(link_logline->linkEndSlop());
      logline->setLinkId(link_logline->linkId());
      logline->setLinkEmbedded(link_logline->linkEmbedded());
      time=time.addMSecs(length);
    }

    //
    // Apply Leading Event Values
    //
    if(logline!=NULL) {
      logline->setGraceTime(grace_time);
      logline->setTimeType(time_type);
      logline->setTransType(trans_type);
    }

    //
    // Clear Leading Event Values
    //
    time_type=RDLogLine::Relative;
    trans_type=event_default_transtype;
    grace_time=-1;
  }
  delete q;

  //
  // Mark Events as Used
  //
  sql=QString("update `IMPORTER_LINES` set ")+
    "`EVENT_USED`='Y' where "+
    "`STATION_NAME`='"+RDEscapeString(event_station->name())+"' && "+
    QString::asprintf("`PROCESS_ID`=%u && ",getpid())+
    QString::asprintf("(`START_HOUR`=%d)&&",start_start_hour)+
    QString::asprintf("(`START_SECS`>=%d)&&",start_start_secs/1000)+
    QString::asprintf("(`START_SECS`<=%d)&&",end_start_secs/1000)+
    "(`EVENT_USED`='N')";
  q=new RDSqlQuery(sql);
  delete q;

  //
  // Autofill
  //
  QTime end_time=link_logline->startTime(RDLogLine::Logged).
    addMSecs(link_logline->linkLength());
  if(event_use_autofill&&(event_start_time<=time)) {
    QTime fill_start_time=time;
    sql=QString("select ")+
      "`AUTOFILLS`.`CART_NUMBER`,"+  // 00
      "`CART`.`FORCED_LENGTH` "+     // 01
      "from `AUTOFILLS` left join `CART` "+
      "on `AUTOFILLS`.`CART_NUMBER`=`CART`.`NUMBER` where "+
      "(`AUTOFILLS`.`SERVICE`='"+RDEscapeString(svcname)+"')&&"+
      QString::asprintf("(`CART`.`FORCED_LENGTH`<=%d)&&",time.msecsTo(end_time))+
      "(`CART`.`FORCED_LENGTH`>0) "+
      "order by `CART`.`FORCED_LENGTH` desc";
    q=new RDSqlQuery(sql);
    bool fit=true;
    while(fit) {
      fit=false;
      while(q->next()&&(fill_start_time<=time)) {
	if((time.addMSecs(q->value(1).toInt())<=end_time)&&
	   (time.addMSecs(q->value(1).toInt())>time)) {
	  e->insert(e->lineCount(),1);
	  logline=e->logLine(e->lineCount()-1);
	  logline->setId(e->nextId());
	  logline->setStartTime(RDLogLine::Logged,time);
	  logline->setType(RDLogLine::Cart);
	  logline->setSource(event_src);
	  logline->setTransType(trans_type);
	  logline->setGraceTime(grace_time);
	  logline->setCartNumber(q->value(0).toUInt());
	  logline->setTimeType(time_type);
	  logline->setEventLength(event_length);
	  logline->setLinkEventName(event_name);
	  logline->setLinkStartTime(link_logline->linkStartTime());
	  logline->setLinkLength(link_logline->linkLength());
	  logline->setLinkStartSlop(link_logline->linkStartSlop());
	  logline->setLinkEndSlop(link_logline->linkEndSlop());
	  logline->setLinkId(link_logline->linkId());
	  logline->setLinkEmbedded(false);
	  time=time.addMSecs(q->value(1).toInt());
	  time_type=RDLogLine::Relative;
	  trans_type=event_default_transtype;
	  grace_time=-1;
	  q->seek(-1);
	  fit=true;
	}
      }
    }
    delete q;
  }

  //
  // Fill Check
  //
  if(event_autofill_slop>=0) {
    int slop=QTime(0,0,0).msecsTo(end_time)-QTime(0,0,0).msecsTo(time);
    if(abs(slop)>=event_autofill_slop) {
      if(slop>0) {
	*errors+=QString("  ")+rda->timeString(time)+
	  " -- \""+event_name+"\" "+QObject::tr("is underscheduled by")+" "+
	  rda->timeString(QTime(0,0,0).addMSecs(slop))+".\n";
      }
      else {
	*errors+=QString("  ")+rda->timeString(time)+
	  " -- \""+event_name+"\" "+QObject::tr("is overscheduled by")+" "+
	  rda->timeString(QTime(0,0,0).addMSecs(-slop))+".\n";
      }
    }
  }
}


QString RDEventLine::propertiesText() const
{
  QString ret;
  QString sql=QString("select ")+
    "`NAME`,"+              // 00
    "`COLOR`,"+             // 01
    "`PREPOSITION`,"+       // 02
    "`FIRST_TRANS_TYPE`,"+  // 03
    "`TIME_TYPE`,"+         // 04
    "`GRACE_TIME`,"+        // 05
    "`USE_AUTOFILL`,"+      // 06
    "`IMPORT_SOURCE`,"+     // 07
    "`NESTED_EVENT` "+      // 08
    "from `EVENTS` where "+
    "`NAME`='"+RDEscapeString(event_name)+"'";
  RDSqlQuery *q=new RDSqlQuery(sql);
  if(q->first()) {
    ret=RDEventLine::
      propertiesText(q->value(2).toInt(),
		     (RDLogLine::TransType)q->value(3).toUInt(),
		     (RDLogLine::TimeType)q->value(4).toUInt(),
		     q->value(5).toInt(),
		     RDBool(q->value(6).toString()),
		     (RDEventLine::ImportSource)q->value(7).toUInt(),
		     !q->value(8).toString().isEmpty());  
  }
  delete q;

  return ret;
}


QString RDEventLine::propertiesText(int prepos_msec,
				    RDLogLine::TransType first_trans,
				    RDLogLine::TimeType time_type,
				    int grace_msec,
				    bool autofill,
				    RDEventLine::ImportSource import_src,
				    bool inline_tfc)
{
  QString ret="";
  QString str;

  if(prepos_msec>=0) {
    ret+=QObject::tr("Cue")+
      "(-"+QTime(0,0,0).addMSecs(prepos_msec).toString("mm:ss")+"), ";
  }

  if(time_type==RDLogLine::Hard) {
    switch(grace_msec) {
    case 0:
      ret+=QObject::tr("Timed(Start), ");
      break;

    case -1:
      ret+=QObject::tr("Timed(MakeNext), ");
      break;

    default:
      ret+=", "+QObject::tr("Timed(Wait)")+" "+
	QTime(0,0,0).addMSecs(grace_msec).toString("mm:ss")+", ";
      break;
    }
  }

  if(autofill) {
    ret+=QObject::tr("Fill")+", ";
  }

  switch(import_src) {
  case RDEventLine::Traffic:
    ret+=QObject::tr("Traffic, ");
    break;

  case RDEventLine::Music:
    ret+=QObject::tr("Music, ");
    break;

  case RDEventLine::Scheduler:
    ret+=QObject::tr("Scheduler, ");
    break;

  default:
    break;
  }

  if(inline_tfc) {
    ret+=QObject::tr("Inline Traffic, ");
  }

  return ret.left(ret.length()-2);
}


static QString RotationReport(
  const RDSchedGeneration *generation,const QString &pool,
  const QString &event,const QString &clock,unsigned selected,
  const RDSchedRotation::Constraints &limits,
  const QList<RDSchedGeneration::History> &recent_titles,
  const QList<RDSchedGeneration::History> &recent_artists,
  const QHash<QString,QStringList> &code_reasons)
{
  QList<unsigned> waiting=generation->waiting(pool);
  QString report=QObject::tr("Rotation reuse: %1 on %2. Reused cart %3. "
                             "Unused carts blocked: %4.").
    arg(event,clock,generation->cartLabel(selected)).
    arg(waiting.size())+"\n";
  for(unsigned number : waiting) {
    QStringList reasons;
    const QString artist=limits.artists.value(number);
    const QString title=limits.titles.value(number);
    for(int i=0;i<recent_titles.size()&&i<limits.title_sep;i++) {
      const RDSchedGeneration::History &row=recent_titles.at(i);
      if(row.artist==artist&&row.title==title) {
        reasons << QObject::tr("Title separation %1. Cart %2 at selection "
                   "#%3 has the same artist and title. Intervening "
                   "picks in this pool: %4. Still needed: %5.").
          arg(limits.title_sep).arg(generation->cartLabel(row.cart)).
          arg(row.stack_id).arg(i).arg(limits.title_sep-i);
        break;
      }
    }
    for(int i=0;i<recent_artists.size()&&i<limits.artist_sep;i++) {
      const RDSchedGeneration::History &row=recent_artists.at(i);
      if(row.artist==artist) {
        reasons << QObject::tr("Artist separation %1. Cart %2 at selection "
                   "#%3 has the same artist. Intervening picks in this "
                   "cart group: %4. Still needed: %5.").
          arg(limits.artist_sep).arg(generation->cartLabel(row.cart)).
          arg(row.stack_id).arg(i).arg(limits.artist_sep-i);
        break;
      }
    }
    for(const QString &code : limits.codes.value(number)) {
      reasons.append(code_reasons.value(code));
    }
    report+="  "+generation->cartLabel(number)+" - "+reasons.join(" ")+
      "\n";
  }
  return report;
}


bool RDEventLine::GenerateMusicSchedEvent(__RDEventLine_GeneratorState *state,
				  const QString &logname,
				  const QString &svcname,
				  const QString &clockname,
				  QString *report,
				  RDSchedGeneration *generation)
{
  int artistsep;
  int titlesep;
  RDLogLine::Source source=RDLogLine::Music;
  RDSchedGeneration *local_generation=NULL;
  RDSchedulerServiceLock *local_lock=NULL;
  if(generation==NULL) {
    QString lock_error;
    local_lock=new RDSchedulerServiceLock(svcname,&lock_error);
    if(!local_lock->isLocked()) {
      *report+=rda->timeString(state->start_time)+" "+QObject::tr("Scheduler lock failed: ")+lock_error+"\n";
      delete local_lock;
      return false;
    }
    local_generation=new RDSchedGeneration(svcname,local_lock);
    generation=local_generation;
  }
  QString generation_error;
  if(!generation->isReady(&generation_error)) {
    *report+=rda->timeString(state->start_time)+" "+QObject::tr("Scheduler context load failed: ")+generation_error+"\n";
    delete local_generation;
    delete local_lock;
    return false;
  }
  state->start_time=state->start_time.addMSecs(state->length);

  if(event_artist_sep>=-1 && event_artist_sep<=50000) {
    artistsep = event_artist_sep;
  }
  else {
    artistsep = 15;
  }

  if(event_title_sep>=-1 && event_title_sep<=50000) {
    titlesep = event_title_sep;
  }
  else {
    titlesep = 100;
  }

  const int position=generation->nextHistoryPosition();
  RDSchedCartList *schedCL=new RDSchedCartList();
  const QList<RDSchedGeneration::Cart> &carts=generation->carts(schedGroup());
  if(!generation->isReady(&generation_error)) {
    *report+=rda->timeString(state->start_time)+" "+QObject::tr("Scheduler context load failed: ")+generation_error+"\n";
    delete schedCL;
    delete local_generation;
    delete local_lock;
    return false;
  }
  QSet<unsigned> playable;
  if(state->airdate.isValid()) {
    const QString time=state->start_time.toString("hh:mm:ss");
    const QString stamp=state->airdate.toString("yyyy-MM-dd")+" "+time;
    const QString sql=QString("select distinct C.NUMBER from CART C ")+
      "left join CUTS U on U.CART_NUMBER=C.NUMBER "+
      "where C.GROUP_NAME='"+RDEscapeString(schedGroup())+"' and ("+
      QString::asprintf("C.TYPE<>%d or (",RDCart::Audio)+
      "U.LENGTH>0 and U."+RDDowCode(state->airdate.dayOfWeek())+"='Y' and "+
      "(U.START_DATETIME is null or U.START_DATETIME<='"+stamp+"') and "+
      "(U.END_DATETIME is null or U.END_DATETIME>='"+stamp+"') and "+
      "(U.START_DAYPART is null or U.START_DAYPART<='"+time+"') and "+
      "(U.END_DAYPART is null or U.END_DAYPART>='"+time+"')))";
    RDSqlQuery query(sql,false);
    if(!query.isActive()) {
      *report+=rda->timeString(state->start_time)+" "+
        QObject::tr("Scheduler cut eligibility check failed: ")+
        query.lastError().text()+"\n";
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }
    while(query.next()) {
      playable.insert(query.value(0).toUInt());
    }
  }

  for(int i=0;i<carts.size();i++) {
    if(state->airdate.isValid()&&!playable.contains(carts.at(i).number)) {
      continue;
    }
    schedCL->insertItem(carts.at(i).number,0,0,carts.at(i).artist,
                        carts.at(i).title,carts.at(i).codes);
  }

  //////////////////////////////////
  //                              //
  // Add deconflicting rules here //
  //                              //
  //////////////////////////////////

  // Reduce schedCL to match requested scheduler code
  if(event_have_code!=""||event_have_code2!="") {
    QStringList codes;
    if(event_have_code!="") {
      codes << event_have_code;
    }
    if(event_have_code2!="") {
      codes << event_have_code2;
    }
    schedCL->retainWithCodes(codes);
  }

  if(schedCL->getNumberOfItems()) {
    // Permanent code bans must not hold a rotation open forever. Temporary
    // artist/title/code restrictions still leave their blocked carts waiting.
    const QList<unsigned> base_rotation_members=schedCL->cartNumbers();
    const QSet<unsigned> base_rotation_set(base_rotation_members.begin(),base_rotation_members.end());
    QSet<unsigned> rotation_set=base_rotation_set;
    const QList<RDSchedGeneration::Rule> &rules=generation->rules(clockname);
    QStringList excluded_codes;
    for(int i=0;i<rules.size();i++) {
      if(rules.at(i).max_row==0) {
        bool applies_to_pool=false;
        for(int j=0;j<carts.size();j++) {
          if(base_rotation_set.contains(carts.at(j).number)&&
             carts.at(j).codes.contains(rules.at(i).code)) {
            rotation_set.remove(carts.at(j).number);
            applies_to_pool=true;
          }
        }
        // An unrelated clock ban must not start another rotation of this pool.
        if(applies_to_pool) excluded_codes << rules.at(i).code;
      }
    }
    QList<unsigned> rotation_members=rotation_set.values();
    QStringList pool_codes;
    if(!HaveCode().trimmed().isEmpty()) pool_codes << HaveCode().trimmed().toUpper();
    if(!HaveCode2().trimmed().isEmpty()) pool_codes << HaveCode2().trimmed().toUpper();
    pool_codes.removeDuplicates();
    pool_codes.sort();
    excluded_codes.removeDuplicates();
    excluded_codes.sort();
    QJsonArray pool_identity;
    pool_identity.append(schedGroup());
    for(int i=0;i<pool_codes.size();i++) pool_identity.append(pool_codes.at(i));
    if(!excluded_codes.isEmpty()) pool_identity.append(QJsonArray::fromStringList(excluded_codes));
    RDSchedRotation::Constraints limits;
    limits.title_sep=titlesep;
    limits.artist_sep=artistsep;
    for(int i=0;i<schedCL->getNumberOfItems();i++) {
      unsigned number=schedCL->getItemCartNumber(i);
      limits.artists.insert(number,schedCL->getItemArtist(i));
      limits.titles.insert(number,schedCL->getItemTitle(i));
      limits.codes.insert(number,schedCL->getItemSchedCodes(i));
    }

    // Song history follows the rotation pool. Artist history follows the
    // whole cart group, including carts outside the event's code filters.
    const QList<RDSchedGeneration::History> recent_titles=
      generation->separationHistory(rotation_set,titlesep);
    QSet<unsigned> group_members;
    if(artistsep>0) {
      group_members.reserve(carts.size());
      for(const RDSchedGeneration::Cart &cart : carts) {
        group_members.insert(cart.number);
      }
    }
    const QList<RDSchedGeneration::History> recent_artists=
      generation->separationHistory(group_members,artistsep);
    if(titlesep>0) {
      schedCL->save();
      QSet<QPair<QString,QString> > songs;
      for(const RDSchedGeneration::History &row : recent_titles) {
        songs.insert(qMakePair(row.artist,row.title));
      }
      schedCL->removeWithSongs(songs);
      if(schedCL->getNumberOfItems()==0) {
        generation->ruleBroken();
        *report+=rda->timeString(state->start_time)+" "+event_name+" "+
          QObject::tr("Rule broken: Title separation. All %1 carts match "
                      "an artist and title from the last %2 selections.").
          arg(rotation_set.size()).arg(titlesep)+"\n";
        limits.title_sep=0;
        schedCL->restore();
      }
    }

    if(artistsep>0) {
      schedCL->save();
      QStringList artists;
      for(const RDSchedGeneration::History &row : recent_artists) {
        artists.push_back(row.artist);
      }
      schedCL->removeWithArtists(artists);
      if(schedCL->getNumberOfItems()==0) {
        generation->ruleBroken();
        *report+=rda->timeString(state->start_time)+" "+event_name+" "+
          QObject::tr("Rule broken: Artist separation. Every remaining "
                      "artist appears in the last %1 cart group "
                      "selections.").
          arg(artistsep)+"\n";
        limits.artist_sep=0;
        schedCL->restore();
      }
    }

    if(!generation->isReady(&generation_error)) {
      *report+=rda->timeString(state->start_time)+" "+QObject::tr("Scheduler context load failed: ")+generation_error+"\n";
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }
    const QList<RDSchedGeneration::History> &history=generation->history();
    QHash<QString,QStringList> code_reasons;
    bool checked_voice_track=false;
    int voice_track_line=0;
    for(const RDSchedGeneration::Rule &rule : rules) {
      const int range=rule.max_row+rule.min_wait;
      QStringList reasons;
      QStringList after;
      after << rule.not_after << rule.or_after << rule.or_after_ii;
      after.removeAll(QString());
      if(!after.isEmpty()) {
        limits.conflicts[rule.code].append(after);
      }

      // History is in stack order. Only the most recent max_row
      // matches can determine when this restriction expires.
      if(rule.max_row==0) {
        reasons << QObject::tr("Clock %1 excludes code %2 (maximum 0).").
          arg(clockname,rule.code);
      }
      else if(rule.min_wait>0) {
        int count=0;
        bool extends_wait=rule.max_row==1;
        QStringList matches;
        for(int i=history.size()-1;i>=0;i--) {
          const RDSchedGeneration::History &row=history.at(i);
          if(row.stack_id<=position-range) {
            break;
          }
          if(!row.codes.contains(rule.code)) {
            continue;
          }
          count++;
          // A shared code only conflicts if this draw can block the
          // next one. High limits on required codes are usually idle.
          if(count==rule.max_row-1&&row.stack_id>position+1-range) {
            extends_wait=true;
          }
          if(rule.max_row<=3||count==rule.max_row) {
            matches.prepend(QString("#%1 %2").arg(row.stack_id).
                            arg(generation->cartLabel(row.cart)));
          }
          if(count==rule.max_row) {
            reasons << QObject::tr("Code %1 reached the maximum of %2 "
                       "on %3 (minimum wait %4). Service picks still "
                       "needed: %5. Blocking selections: %6.").
              arg(rule.code).arg(rule.max_row).arg(clockname).
              arg(rule.min_wait).arg(row.stack_id+range-position).
              arg(matches.join(", "));
            break;
          }
        }
        if(extends_wait) {
          limits.conflicts[rule.code].append(rule.code);
        }
      }
      if(!history.isEmpty()&&history.last().stack_id==position-1) {
        for(const QString &code : after) {
          if(history.last().codes.contains(code)) {
            reasons << QObject::tr("Clock %1 forbids %2 after %3. "
                       "Previous cart %4 carried %3.").
              arg(clockname,rule.code,code,
                  generation->cartLabel(history.last().cart));
          }
        }
      }
      if(rule.not_after_voice_track) {
        if(!checked_voice_track) {
          // Inspect the log, since markers and fixed audio are absent from
          // the scheduler selection history.
          const QString sql=QString("select `TYPE`,`SOURCE`,`COUNT` from "
                                    "`LOG_LINES` where `LOG_NAME`='%1' "
                                    "and `COUNT`<%2 and `TYPE` in "
                                    "(%3,%4,%5,%6,%7,%8) "
                                    "order by `COUNT` desc limit 1").
            arg(RDEscapeString(logname)).arg(state->count).
            arg(RDLogLine::Cart).arg(RDLogLine::Track).arg(RDLogLine::Macro).
            arg(RDLogLine::MusicLink).arg(RDLogLine::TrafficLink).
            arg(RDLogLine::Chain);
          RDSqlQuery q(sql,false);
          if(!q.isActive()) {
            *report+=QObject::tr("Unable to check the previous log event: "
                                 "%1").
              arg(q.lastError().text())+"\n";
            delete schedCL;
            delete local_generation;
            delete local_lock;
            return false;
          }
          if(q.first()&&(q.value(0).toInt()==RDLogLine::Track||
                         q.value(1).toInt()==RDLogLine::Tracker)) {
            voice_track_line=q.value(2).toInt()+1;
          }
          checked_voice_track=true;
        }
        if(voice_track_line>0) {
          reasons << QObject::tr("Clock %1 forbids %2 after a voice track. "
                                 "Voice track at log line %3.").
            arg(clockname,rule.code).arg(voice_track_line);
        }
      }
      if(!reasons.isEmpty()) {
        schedCL->save();
        schedCL->removeWithCode(rule.code);
        if(schedCL->getNumberOfItems()==0) {
          generation->ruleBroken();
          *report+=rda->timeString(state->start_time)+" "+event_name+" "+
            QObject::tr("Rule broken: ")+reasons.join(" ")+"\n";
          schedCL->restore();
        }
        else {
          code_reasons.insert(rule.code,reasons);
        }
      }
    }

    ////////////////////////////////
    //                            //
    // End of deconflicting rules //
    //                            //
    ////////////////////////////////
      
    //
    // Draw without replacement from the persistent shuffled rotation.
    //
    QList<unsigned> eligible=schedCL->cartNumbers();
    QList<unsigned> normally_allowed;
    for(int i=0;i<eligible.size();i++) {
      if(rotation_set.contains(eligible.at(i))) normally_allowed << eligible.at(i);
    }
    if(normally_allowed.isEmpty()) {
      // Rule relaxation can exceptionally admit a prohibited cart. It must not
      // add permanently prohibited songs to the normal rotation's waiting bag.
      pool_identity.append("relaxed permanent exclusions");
      rotation_members=base_rotation_members;
    }
    else eligible=normally_allowed;
    const QString pool_key=QString::fromUtf8(QJsonDocument(pool_identity).toJson(QJsonDocument::Compact));
    bool rotation_reused=false;
    unsigned selected_cart=generation->
      selectCart(pool_key,rotation_members,eligible,&rotation_reused,
                 &generation_error,&limits);
    if(selected_cart==0) {
      *report+=rda->timeString(state->start_time)+" "+
        QObject::tr("Scheduler shuffle selection failed: ")+generation_error+"\n";
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }
    if(rotation_reused) {
      generation->rotationReused();
      *report+=rda->timeString(state->start_time)+" "+
        RotationReport(generation,pool_key,event_name,clockname,
                       selected_cart,limits,recent_titles,recent_artists,
                       code_reasons);
    }
    int schedpos=schedCL->itemIndex(selected_cart);
    QString sql=QString("insert into `LOG_LINES` set ")+
      "`LOG_NAME`=\""+RDEscapeString(logname)+"\","+
      QString::asprintf("`LINE_ID`=%d,",state->count)+
      QString::asprintf("`COUNT`=%d,",state->count)+
      QString::asprintf("`TYPE`=%d,",RDLogLine::Cart)+
      QString::asprintf("`SOURCE`=%d,",source)+
      QString::asprintf("`START_TIME`=%d,",QTime(0,0,0).msecsTo(state->start_time))+
      QString::asprintf("`GRACE_TIME`=%d,",state->grace_time)+
      QString::asprintf("`CART_NUMBER`=%u,",schedCL->getItemCartNumber(schedpos))+
      QString::asprintf("`TIME_TYPE`=%d,",state->time_type)+
      QString::asprintf("`TRANS_TYPE`=%d,",state->trans_type)+
      "`EXT_START_TIME`="+RDCheckDateTime(state->start_time,"hh:mm:ss")+","+
      QString::asprintf("`EVENT_LENGTH`=%d",event_length);
    QString err_msg;
    if(!generation->canWrite(&err_msg)) {
      *report+=rda->timeString(state->start_time)+" "+
        QObject::tr("Scheduler write aborted before LOG_LINES insert: ")+err_msg+"\n";
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }

    bool ok=false;
    unsigned log_line_id=RDSchedGeneration::insertNoReconnect(sql,&ok,&err_msg);
    if(!ok||log_line_id==0) {
      *report+=rda->timeString(state->start_time)+" "+
        QObject::tr("Scheduler LOG_LINES write failed; exact row ID is uncertain: ")+
        err_msg+"\n";
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }

    sql=QString("insert into `STACK_LINES` set ")+
      "`SERVICE_NAME`='"+RDEscapeString(svcname)+"',"+
      "`SCHEDULED_AT`=now(),"+
      QString::asprintf("`SCHED_STACK_ID`=%u,",generation->nextStackId())+
      QString::asprintf("`CART`=%u,",schedCL->getItemCartNumber(schedpos))+
      "`ARTIST`='"+RDEscapeString(schedCL->getItemArtist(schedpos))+"',"+
      "`TITLE`='"+RDEscapeString(schedCL->getItemTitle(schedpos))+"'";
    unsigned stack_line_id=RDSchedGeneration::insertNoReconnect(sql,&ok,&err_msg);
    if(!ok||stack_line_id==0) {
      const unsigned known_stack_line_id=ok ? stack_line_id : 0;
      QString cleanup_error;
      bool cleaned=generation->cleanupPartialWrite(log_line_id,
                                                    known_stack_line_id,
                                                    &cleanup_error);
      *report+=rda->timeString(state->start_time)+" "+
        QObject::tr("Scheduler history write failed; LOG_LINES.ID=%1, "
                    "STACK_LINES.ID is uncertain: ").arg(log_line_id)+
        err_msg+"\n";
      if(!cleaned) {
        *report+=QObject::tr("Scheduler cleanup aborted; ")+cleanup_error+"\n";
      }
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }

    QStringList codes=schedCL->getItemSchedCodes(schedpos);
    for(int i=0;i<codes.size();i++) {
      sql=QString("insert into `STACK_SCHED_CODES` set ")+
        QString::asprintf("`STACK_LINES_ID`=%u,",stack_line_id)+
        "`SCHED_CODE`='"+RDEscapeString(codes.at(i))+"'";
      if(!RDSchedGeneration::applyNoReconnect(sql,&err_msg)) {
        QString cleanup_error;
        bool cleaned=generation->cleanupPartialWrite(log_line_id,stack_line_id,
                                                      &cleanup_error);
        *report+=rda->timeString(state->start_time)+" "+
          QObject::tr("Scheduler code history write failed; LOG_LINES.ID=%1, "
                      "STACK_LINES.ID=%2: ").arg(log_line_id).arg(stack_line_id)+
          err_msg+"\n";
        if(!cleaned) {
          *report+=QObject::tr("Scheduler cleanup aborted; ")+cleanup_error+"\n";
        }
        delete schedCL;
        delete local_generation;
        delete local_lock;
        return false;
      }
    }
    if(!generation->record(selected_cart,schedCL->getItemArtist(schedpos),
                            schedCL->getItemTitle(schedpos),codes,&err_msg)) {
      *report+=rda->timeString(state->start_time)+" "+
        QObject::tr("Scheduler shuffle checkpoint failed after recording cart %1; generation stopped: ").arg(selected_cart)+err_msg+"\n";
      delete schedCL;
      delete local_generation;
      delete local_lock;
      return false;
    }
    state->count++;
    delete schedCL;
    delete local_generation;
    delete local_lock;
    return true;
  }
  else {
    // We don't have any carts to work with
    generation->slotUnfilled();
    *report+=rda->timeString(state->start_time)+
      " "+QObject::tr("No carts found in group")+" "+schedGroup();
    if(!HaveCode().isEmpty()) {
      *report+=QObject::tr(" with sched code(s): ")+HaveCode()+" "+HaveCode2();
    }
    *report+="\n";
    
    delete schedCL;
  }
  delete local_generation;
  delete local_lock;
  return true;
}


int RDEventLine::GetLength(unsigned cartnum,int def_length)
{
  RDCart *cart=new RDCart(cartnum);
  if(!cart->exists()) {
    delete cart;
    return def_length;
  }
  int length=cart->forcedLength();
  delete cart;
  return length;
}
