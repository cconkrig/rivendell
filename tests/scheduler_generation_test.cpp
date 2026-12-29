// scheduler_generation_test.cpp
//
// Exercise the scheduler generation cache against a disposable MariaDB copy.
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QRegularExpression>

#include <rdschedgeneration.h>
#include <rdschedhistoryretention.h>
#include <rdschedrotationstore.h>
#include <rdevent_line.h>
#include <rdapplication.h>
#include <rdconfig.h>
#include <rdsvc.h>
#include <rdlog.h>

class RestrictedSchedulerUser
{
 public:
  RestrictedSchedulerUser()
    : created(false)
  {
  }

  ~RestrictedSchedulerUser()
  {
    restoreDefaultConnection();
    if(created) {
      QSqlQuery q(admin_db);
      q.exec("drop user if exists '"+user_name+"'@'localhost'");
    }
    if(admin_db.isOpen()) admin_db.close();
    QString connection_name=admin_db.connectionName();
    admin_db=QSqlDatabase();
    if(!connection_name.isEmpty()) QSqlDatabase::removeDatabase(connection_name);
  }

  bool create(const QString &database,const QString &socket,QString *err_msg,
              bool allow_parent_delete=true,bool allow_rotation_write=true)
  {
    user_name=QString("rdschedtest_%1_%2").
      arg(QCoreApplication::applicationPid()).
      arg(QDateTime::currentMSecsSinceEpoch());
    password="scheduler_test_password";
    admin_db=QSqlDatabase::addDatabase("QMYSQL","scheduler_admin");
    admin_db.setHostName("localhost");
    admin_db.setUserName("root");
    admin_db.setDatabaseName(database);
    admin_db.setConnectOptions("UNIX_SOCKET="+socket);
    if(!admin_db.open()) {
      if(err_msg!=NULL) *err_msg=admin_db.lastError().text();
      return false;
    }
    if(!exec("create user '"+user_name+"'@'localhost' identified by '"+
             password+"'",err_msg)) return false;
    created=true;
    if(!exec("grant select on `"+database+"`.* to '"+user_name+"'@'localhost'",err_msg)||
       !exec("grant delete on `"+database+"`.`STACK_SCHED_CODES` to '"+
             user_name+"'@'localhost'",err_msg)) return false;
    if(allow_parent_delete&&
       (!exec("grant insert,delete on `"+database+"`.`LOG_LINES` to '"+
              user_name+"'@'localhost'",err_msg)||
        !exec("grant insert,delete on `"+database+"`.`STACK_LINES` to '"+
              user_name+"'@'localhost'",err_msg))) return false;
    if(allow_parent_delete&&allow_rotation_write&&
       !exec("grant insert,update on `"+database+"`.`RDX_9F3A2D71_SCHED_ROTATION` to '"+
             user_name+"'@'localhost'",err_msg)) return false;
    return true;
  }

  const QString &userName() const { return user_name; }
  const QString &passwordValue() const { return password; }

  bool useDefaultConnection(const QSqlDatabase &db,QString *err_msg)
  {
    default_db=db;
    default_db.close();
    default_db.setUserName(user_name);
    default_db.setPassword(password);
    restricted_connection=default_db.open();
    if(!restricted_connection&&err_msg!=NULL) *err_msg=default_db.lastError().text();
    return restricted_connection;
  }

  bool restoreDefaultConnection()
  {
    if(!default_db.isValid()) return true;
    default_db.close();
    default_db.setUserName("root");
    default_db.setPassword(QString());
    restricted_connection=false;
    return default_db.open();
  }

 private:
  bool exec(const QString &sql,QString *err_msg)
  {
    QSqlQuery q(admin_db);
    if(q.exec(sql)) return true;
    if(err_msg!=NULL) *err_msg=q.lastError().text();
    return false;
  }

  QSqlDatabase admin_db;
  QString user_name;
  QString password;
  QSqlDatabase default_db;
  bool created;
  bool restricted_connection=false;
};

static bool Exec(const QString &sql)
{
  QSqlQuery q;
  if(q.exec(sql)) return true;
  fprintf(stderr,"scheduler_generation_test: %s\n%s\n",
	  q.lastError().text().toUtf8().constData(),sql.toUtf8().constData());
  return false;
}

static bool Expect(bool value,const char *message)
{
  if(value) return true;
  fprintf(stderr,"scheduler_generation_test: assertion failed: %s\n",message);
  return false;
}

static bool InsertHistory(const QString &service,int stack_id,unsigned cart,
                          const QString &artist,const QString &title,
                          const QString &code)
{
  QSqlQuery q;
  q.prepare("insert into `STACK_LINES` set `SERVICE_NAME`=:SERVICE_NAME,"
            "`SCHED_STACK_ID`=:SCHED_STACK_ID,`CART`=:CART,"
            "`ARTIST`=:ARTIST,`TITLE`=:TITLE");
  q.bindValue(":SERVICE_NAME",service);
  q.bindValue(":SCHED_STACK_ID",stack_id);
  q.bindValue(":CART",cart);
  q.bindValue(":ARTIST",artist);
  q.bindValue(":TITLE",title);
  if(!q.exec()) return false;
  unsigned id=q.lastInsertId().toUInt();
  if(id==0) return false;
  q.prepare("insert into `STACK_SCHED_CODES` set `STACK_LINES_ID`=:STACK_LINES_ID,"
            "`SCHED_CODE`=:SCHED_CODE");
  q.bindValue(":STACK_LINES_ID",id);
  q.bindValue(":SCHED_CODE",code);
  return q.exec();
}

static unsigned InsertLogLine(const QString &log_name,int count)
{
  QSqlQuery q;
  q.prepare("insert into `LOG_LINES` set `LOG_NAME`=:LOG_NAME,"
            "`LINE_ID`=:LINE_ID,`COUNT`=:COUNT,`TYPE`=0,`SOURCE`=0,"
            "`START_TIME`=0,`GRACE_TIME`=-1,`CART_NUMBER`=0,"
            "`TIME_TYPE`=0,`TRANS_TYPE`=0,`EVENT_LENGTH`=0");
  q.bindValue(":LOG_NAME",log_name);
  q.bindValue(":LINE_ID",count);
  q.bindValue(":COUNT",count);
  if(!q.exec()) {
    fprintf(stderr,"scheduler_generation_test: %s\n",
            q.lastError().text().toUtf8().constData());
    return 0;
  }
  return q.lastInsertId().toUInt();
}

static bool RowExists(const QString &table,unsigned id)
{
  QSqlQuery q;
  q.prepare("select 1 from `"+table+"` where `ID`=:ID");
  q.bindValue(":ID",id);
  return q.exec()&&q.next();
}

static int StackCodeCount(unsigned stack_line_id)
{
  QSqlQuery q;
  q.prepare("select count(*) from `STACK_SCHED_CODES` where `STACK_LINES_ID`=:ID");
  q.bindValue(":ID",stack_line_id);
  if(!q.exec()||!q.next()) return -1;
  return q.value(0).toInt();
}

static int ServiceStackCount(const QString &service)
{
  QSqlQuery q;
  q.prepare("select count(*) from `STACK_LINES` where `SERVICE_NAME`=:SERVICE_NAME");
  q.bindValue(":SERVICE_NAME",service);
  if(!q.exec()||!q.next()) return -1;
  return q.value(0).toInt();
}

static QString TableEngine(const QString &table)
{
  QSqlQuery q;
  if(!q.exec("show table status like '"+table+"'")||!q.next()) return QString();
  return q.value("Engine").toString();
}

static unsigned LastScheduledCart(const QString &service)
{
  QSqlQuery q;
  q.prepare("select `CART` from `STACK_LINES` where `SERVICE_NAME`=:SERVICE_NAME "
            "order by `SCHED_STACK_ID` desc,`ID` desc limit 1");
  q.bindValue(":SERVICE_NAME",service);
  if(!q.exec()||!q.next()) return 0;
  return q.value(0).toUInt();
}

static int LogLineCount(const QString &log_name)
{
  QSqlQuery q;
  q.prepare("select count(*) from `LOG_LINES` where `LOG_NAME`=:LOG_NAME");
  q.bindValue(":LOG_NAME",log_name);
  if(!q.exec()||!q.next()) return -1;
  return q.value(0).toInt();
}

static int ServiceStackCodeCount(const QString &service)
{
  QSqlQuery q;
  q.prepare("select count(*) from `STACK_SCHED_CODES` inner join `STACK_LINES` "
            "on `STACK_SCHED_CODES`.`STACK_LINES_ID`=`STACK_LINES`.`ID` "
            "where `STACK_LINES`.`SERVICE_NAME`=:SERVICE_NAME");
  q.bindValue(":SERVICE_NAME",service);
  if(!q.exec()||!q.next()) return -1;
  return q.value(0).toInt();
}

static unsigned StackRowId(const QString &service,int stack_id)
{
  QSqlQuery q;
  q.prepare("select `ID` from `STACK_LINES` where `SERVICE_NAME`=:SERVICE_NAME "
            "and `SCHED_STACK_ID`=:SCHED_STACK_ID order by `ID` desc limit 1");
  q.bindValue(":SERVICE_NAME",service);
  q.bindValue(":SCHED_STACK_ID",stack_id);
  if(!q.exec()||!q.next()) return 0;
  return q.value(0).toUInt();
}

static int PurgeRecentWindow()
{
  int window=1;
  const QStringList queries=QStringList()
    << "select MAX(`ARTISTSEP`) from `CLOCKS`"
    << "select MAX(case when `ARTIST_SEP`>=-1 and `ARTIST_SEP`<=50000 then `ARTIST_SEP` else 15 end) from `EVENTS`"
    << "select MAX(greatest(coalesce(`TITLE_SEP`,0),case when `TITLE_SEP`>=-1 and `TITLE_SEP`<=50000 then `TITLE_SEP` else 100 end)) from `EVENTS`"
    << "select MAX(cast(`MAX_ROW` as signed)+cast(`MIN_WAIT` as signed)) from `RULE_LINES`";
  for(int i=0;i<queries.size();i++) {
    QSqlQuery q;
    if(!q.exec(queries.at(i))||!q.next()) return -1;
    if(!q.value(0).isNull()) window=qMax(window,q.value(0).toInt());
  }
  return window;
}

static bool ScopedSeparationCase(int scenario,bool artist)
{
  const unsigned base=904000+scenario*10;
  const QString service=QString("TSTSCOPE%1").arg(scenario);
  const QString group=scenario==5 ? "MUSIC" :
    QString("FILTER%1").arg(scenario);
  const QString clock=service+"CLK";
  const QString code=QString("SEL%1").arg(scenario);
  const int filters=scenario%3;
  // With code filters, cart 4 is in a different pool of the same group.
  // The unfiltered case instead uses the cart banned by this clock.
  const int other_pool=filters>0 ? 4 : 6;
  for(int i=0;i<7;i++) {
    const bool outside=i==5||(i==4&&filters==0);
    const QString category=outside ? "OUTSIDE" : group;
    const QString who=i<2||(artist&&i==other_pool) ?
      "recentartist" : QString("artist%1").arg(i);
    // The only safe song shares the title, but has a different artist.
    const QString title=i<3 ? "recenttitle" : QString("title%1").arg(i);
    if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,"
                     "`GROUP_NAME`='%2',`ARTIST`='%3',`TITLE`='%4'").
             arg(base+i).arg(category,who,title))) {
      return false;
    }
    if(i!=4||filters==2) {
      if(!Exec(QString("insert into `CART_SCHED_CODES` set "
                       "`CART_NUMBER`=%1,`SCHED_CODE`='%2'").
               arg(base+i).arg(code))) {
        return false;
      }
    }
    if(i!=4) {
      if(!Exec(QString("insert into `CART_SCHED_CODES` set "
                       "`CART_NUMBER`=%1,`SCHED_CODE`='BOTH'").arg(base+i))) {
        return false;
      }
    }
  }
  if(!Exec(QString("insert into `CART_SCHED_CODES` set "
                   "`CART_NUMBER`=%1,`SCHED_CODE`='BAN'").arg(base+6))||
     !Exec(QString("insert into `SERVICES` set `NAME`='%1'").arg(service))||
     !Exec(QString("insert into `EVENTS` set `NAME`='%1',"
                   "`SCHED_GROUP`='%2',`HAVE_CODE`='%3',`HAVE_CODE2`='%4',"
                   "`TITLE_SEP`=%5,`ARTIST_SEP`=%6").
           arg(service,group,filters>0 ? " "+code.toLower()+" " : "",
               filters==2 ? " both " : "").
           arg(artist ? -1 : 4).arg(artist ? 4 : -1))||
     !Exec(QString("insert into `CLOCK_LINES` set `CLOCK_NAME`='%1',"
                   "`EVENT_NAME`='%2',`START_TIME`=0,`LENGTH`=1000").
           arg(clock.toLower(),service))||
     !Exec(QString("insert into `RULE_LINES` set `CLOCK_NAME`='%1',"
                   "`CODE`='BAN',`MAX_ROW`=0,`MIN_WAIT`=0").arg(clock))) {
    return false;
  }
  // A broader event sharing this category must not replace the narrow scope.
  if(!artist&&!Exec(QString("insert into `EVENTS` set `NAME`='%1W',"
                   "`SCHED_GROUP`='%2',`TITLE_SEP`=4,`ARTIST_SEP`=4").
           arg(service,group))) {
    return false;
  }
  const unsigned earlier_cart=artist ? base+other_pool : base;
  const QString earlier_title=artist ? QString("title%1").arg(other_pool) :
    "recenttitle";
  if(!InsertHistory(service,1,base+2,"artist2","recenttitle",code)||
     !InsertHistory(service,2,earlier_cart,"recentartist",earlier_title,code)||
     !InsertHistory(service,3,earlier_cart,"recentartist",earlier_title,code)||
     !InsertHistory(service,4,base+3,"artist3","title3",code)||
     !InsertHistory(service,5,base+3,"artist3","title3",code)) {
    return false;
  }
  for(int i=0;i<30;i++) {
    const unsigned noise_cart=artist ? base+5 : base+4+i%3;
    if(!InsertHistory(service,6+i,noise_cart,"noise","noise",code)) {
      return false;
    }
  }
  QJsonArray identity;
  identity.append(group);
  if(filters>0) {
    QStringList codes;
    codes << code;
    if(filters==2) {
      codes << "BOTH";
    }
    codes.sort();
    for(const QString &value:codes) {
      identity.append(value);
    }
  }
  QJsonArray banned;
  banned.append("BAN");
  identity.append(banned);
  QJsonArray members;
  for(int i=0;i<4;i++) {
    members.append(int(base+i));
  }
  QJsonArray remaining;
  remaining.append(int(base+1));
  QJsonObject pool;
  pool.insert("key",QString::fromUtf8(
    QJsonDocument(identity).toJson(QJsonDocument::Compact)));
  pool.insert("members",members);
  pool.insert("remaining",remaining);
  QJsonArray pools;
  pools.append(pool);
  QJsonObject state;
  state.insert("format_version",1);
  state.insert("last_sequence",35);
  state.insert("pools",pools);
  QString error;
  if(!RDSchedRotationStore::write(service,
       QJsonDocument(state).toJson(QJsonDocument::Compact),&error)) {
    return false;
  }
  {
    RDSchedulerServiceLock lock(service,&error);
    RDSchedGeneration generation(service,&lock);
    RDEventLine event(NULL);
    event.setName(service);
    if(!event.load()) {
      return false;
    }
    event.setImportSource(RDEventLine::Scheduler);
    QString report;
    if(!Expect(event.generateLog("TSTSCOPELOG",service,clock,&report,
                                 &generation),"filtered event generates")||
       !Expect(generation.history().last().cart==base+2,
               "separation excludes the blocked song or artist")||
       !Expect(!report.contains("Rule broken:"),
               "filtered separation finds a safe title/artist")||
       !Expect(report.contains("Rotation reuse: "+service)&&
               report.contains(clock)&&report.contains("selection #3")&&
               report.contains(QString::number(base+1))&&
               report.contains(QString::number(base+2))&&
               report.contains(QString::number(earlier_cart))&&
               report.contains("Still needed: 2")&&
               (artist ? report.contains("Artist separation 4")&&
                report.contains("picks in this cart group") :
                report.contains("Title separation 4")),
               "reuse identifies conflict, rule, wait and fallback")) {
      fprintf(stderr,"scope=%d report=%s\n",scenario,
              report.toUtf8().constData());
      return false;
    }
  }
  if(artist&&
     (!InsertHistory(service,37,earlier_cart,"recentartist",earlier_title,
                     code)||
      !InsertHistory(service,38,earlier_cart,"recentartist",earlier_title,
                     code))) {
    return false;
  }
  const unsigned duplicate=StackRowId(service,artist ? 37 : 4);
  const int outside_start=artist ? 39 : 37;
  for(int i=0;i<1000;i++) {
    if(!InsertHistory(service,outside_start+i,base+5,"outside","outside",
                      code)) {
      return false;
    }
  }
  state.insert("last_sequence",outside_start+999);
  if(!RDSchedRotationStore::write(service,
       QJsonDocument(state).toJson(QJsonDocument::Compact),&error)||
     !Expect(RDSchedHistoryRetention::purge(&error),
             "filtered history maintenance succeeds")||
     !Expect(RowExists("STACK_LINES",duplicate)&&
             StackCodeCount(duplicate)==1,
             "maintenance keeps duplicate history "
             "for each separation window")) {
    return false;
  }
  if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,"
                   "`GROUP_NAME`='%2',`ARTIST`='fresh',`TITLE`='fresh'").
           arg(base+8).arg(group))||
     !Exec(QString("insert into `CART_SCHED_CODES` set `CART_NUMBER`=%1,"
                   "`SCHED_CODE`='%2'").arg(base+8).arg(code))||
     !Exec(QString("insert into `CART_SCHED_CODES` set `CART_NUMBER`=%1,"
                   "`SCHED_CODE`='BOTH'").arg(base+8))) {
    return false;
  }
  RDSchedulerServiceLock lock(service,&error);
  RDSchedGeneration restarted(service,&lock);
  RDEventLine event(NULL);
  event.setName(service);
  if(!event.load()) {
    return false;
  }
  event.setImportSource(RDEventLine::Scheduler);
  QString report;
  if(!Expect(event.generateLog("TSTSCOPELOG",service,clock,
                              &report,&restarted),
             "filtered event resumes after maintenance")||
     !Expect(restarted.history().last().cart==base+8&&
             !report.contains("Rule broken:"),
             "restart preserves the event's artist or title window")) {
    return false;
  }
  printf("scope %d: category, %d required codes, permanent ban, %s, "
         "maintenance and restart passed\n",scenario,filters,
         artist ? "artist" : "title");
  return true;
}


static bool MusicSeparationCase(const QString &service,bool artist_separation)
{
  // Match the incident's 264 intervening songs and 162 nonmusic selections.
  // An exhausted bag must not make the recent song (or artist) eligible.
  if(!Exec(QString("insert into `SERVICES` set `NAME`='%1'").arg(service))||
     !Exec(QString("insert into `EVENTS` set `NAME`='%1',`SCHED_GROUP`='MUSIC',"
                   "`HAVE_CODE`='TSTMUS',`TITLE_SEP`=%2,`ARTIST_SEP`=%3").
           arg(service).arg(artist_separation ? -1 : 411).
           arg(artist_separation ? 411 : -1))||
     !InsertHistory(service,1,903002,"safeartist","safetitle","TSTMUS")) return false;
  // Keep the safe song outside the 411-song window while Baby, Baby remains
  // inside it; otherwise this fixture would legitimately relax an empty pool.
  for(int i=0;i<148;i++) {
    if(!InsertHistory(service,2+i,903001,"fillerartist","fillertitle","TSTMUS")) return false;
  }
  if(!InsertHistory(service,150,903000,"amygrant","baby,baby","TSTMUS")) return false;
  for(int i=0;i<264;i++) {
    if(!InsertHistory(service,151+i,903001,"fillerartist","fillertitle","TSTMUS")) return false;
  }
  for(int i=0;i<162;i++) {
    if(!InsertHistory(service,415+i,902001,"imaging","imaging","RULE")) return false;
  }
  QJsonArray members;
  members.append(903000); members.append(903001); members.append(903002);
  QJsonObject pool;
  pool.insert("key","[\"MUSIC\",\"TSTMUS\"]");
  pool.insert("members",members);
  pool.insert("remaining",QJsonArray());
  QJsonArray pools; pools.append(pool);
  QJsonObject state;
  state.insert("format_version",1);
  state.insert("last_sequence",576);
  state.insert("pools",pools);
  QString error;
  if(!RDSchedRotationStore::write(service,QJsonDocument(state).toJson(QJsonDocument::Compact),&error)) return false;
  {
    RDSchedulerServiceLock lock(service,&error);
    RDSchedGeneration::setTestSeed(0); // The old all-entry window chooses Baby, Baby.
    RDSchedGeneration generation(service,&lock);
    RDEventLine event(NULL);
    event.setName(service);
    if(!Expect(event.load(),"music separation event loads")) return false;
    event.setImportSource(RDEventLine::Scheduler);
    QString report;
    if(!Expect(event.generateLog("TSTMUSICLOG",service,"TSTMUSCLK",&report,&generation),
               "music event generates after an exhausted rotation")||
       !Expect(generation.history().last().cart==903002,
               artist_separation ? "nonmusic entries do not expire music artist separation at rollover" :
                                   "Baby Baby remains title-blocked across rollover after only 264 songs")||
       !Expect(report.isEmpty(),"a safe song avoids separation relaxation")) return false;
  }
  // Drive the repeated music history outside the old global maintenance
  // window. Counting songs requires keeping these duplicate music rows too.
  unsigned first_filler_id=StackRowId(service,151);
  for(int i=0;i<2000;i++) {
    if(!InsertHistory(service,578+i,902001,"imaging","imaging","RULE")) return false;
  }
  QByteArray recorded_state;
  bool state_exists=false;
  if(!RDSchedRotationStore::read(service,&recorded_state,&state_exists,&error)||!state_exists) return false;
  state=QJsonDocument::fromJson(recorded_state).object();
  state.insert("last_sequence",2577);
  if(!RDSchedRotationStore::write(service,QJsonDocument(state).toJson(QJsonDocument::Compact),&error)) return false;
  if(!Expect(RDSchedHistoryRetention::purge(&error),"music-window maintenance succeeds")||
     !Expect(RowExists("STACK_LINES",first_filler_id)&&StackCodeCount(first_filler_id)==1,
             "maintenance retains duplicate rows within the song separation window")) return false;
  RDSchedulerServiceLock restart_lock(service,&error);
  RDSchedGeneration restarted(service,&restart_lock);
  RDEventLine restarted_event(NULL);
  restarted_event.setName(service);
  if(!restarted_event.load()) return false;
  restarted_event.setImportSource(RDEventLine::Scheduler);
  // The safe song is also recent now, so provide a distinct unplayed member.
  if(!Exec("insert ignore into `CART` set `NUMBER`=903003,`TYPE`=1,"
           "`GROUP_NAME`='MUSIC',`ARTIST`='newartist',`TITLE`='newtitle'")||
     !Exec("insert ignore into `CART_SCHED_CODES` set `CART_NUMBER`=903003,`SCHED_CODE`='TSTMUS'")) return false;
  QString report;
  if(!Expect(restarted_event.generateLog("TSTMUSICLOG",service,"TSTMUSCLK",&report,&restarted),
             "music event resumes after maintenance")||
     !Expect(restarted.history().last().cart==903003&&report.isEmpty(),
             "restart retains song separation despite thousands of imaging selections")) return false;
  fprintf(stdout,"music %s separation: rollover, 264 songs/162 imaging entries, maintenance and restart passed\n",
          artist_separation ? "artist" : "title");
  return true;
}

static bool MusicRotationCycles()
{
  for(unsigned i=0;i<18;i++) {
    if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,`GROUP_NAME`='MUSIC',"
                     "`ARTIST`='cycleartist%2',`TITLE`='cycletitle%3'").arg(903100+i).arg(i/2).arg(i))||
       !Exec(QString("insert into `CART_SCHED_CODES` set `CART_NUMBER`=%1,`SCHED_CODE`='TSTCYCLE'").arg(903100+i))) return false;
  }
  if(!Exec("insert into `SERVICES` set `NAME`='TSTMUSCYC'")||
     !Exec("insert into `EVENTS` set `NAME`='TSTMUSCYC',`SCHED_GROUP`='MUSIC',"
           "`HAVE_CODE`='TSTCYCLE',`TITLE_SEP`=8,`ARTIST_SEP`=3")||
     !Exec("insert into `EVENTS` set `NAME`='TSTMUSIMG',`SCHED_GROUP`='TSTRULE',"
           "`HAVE_CODE`='RULE',`TITLE_SEP`=-1,`ARTIST_SEP`=-1")) return false;
  unsigned copied_id=InsertLogLine("TSTMUSCOPY",0);
  if(copied_id==0||!Exec(QString("update `LOG_LINES` set `CART_NUMBER`=903100,"
                                "`START_TIME`=57600000 where `ID`=%1").arg(copied_id))) return false;
  QList<unsigned> played;
  QSet<unsigned> coverage;
  QString error;
  RDSchedulerServiceLock lock("TSTMUSCYC",&error);
  for(int batch=0;batch<4;batch++) {
    RDSchedGeneration generation("TSTMUSCYC",&lock);
    RDEventLine music(NULL),imaging(NULL);
    music.setName("TSTMUSCYC"); imaging.setName("TSTMUSIMG");
    if(!music.load()||!imaging.load()) return false;
    music.setImportSource(RDEventLine::Scheduler);
    imaging.setImportSource(RDEventLine::Scheduler);
    QString report;
    for(int i=0;i<18;i++) {
      if(!music.generateLog("TSTCYCLOG","TSTMUSCYC","TSTMUSCLK",&report,&generation)) return false;
      unsigned selected=generation.history().last().cart;
      for(int j=qMax(0,played.size()-8);j<played.size();j++) {
        if(!Expect(selected!=played.at(j),"music title spacing holds through repeated rotation boundaries")) return false;
      }
      for(int j=qMax(0,played.size()-3);j<played.size();j++) {
        if(!Expect((selected-903100)/2!=(played.at(j)-903100)/2,
                   "music artist spacing counts songs despite interleaved imaging")) return false;
      }
      played << selected; coverage.insert(selected);
      for(int j=0;j<3;j++) {
        if(!imaging.generateLog("TSTCYCLOG","TSTMUSCYC","TSTMUSCLK",&report,&generation)) return false;
      }
    }
    if(!Expect(!report.contains("Rule broken:"),"music rotations need no separation relaxation")||
       !Expect(RDSchedHistoryRetention::purge(&error),"music rotation maintenance succeeds between restarts")) return false;
  }
  if(!Expect(coverage.size()==18,"every music member remains reachable across protected rotations")||
     !Expect(RowExists("LOG_LINES",copied_id),"intentional copied log entry is preserved")) return false;
  QSqlQuery copied;
  if(!Expect(copied.exec(QString("select `SOURCE`,`CART_NUMBER`,`START_TIME` from `LOG_LINES` where `ID`=%1").arg(copied_id))&&
             copied.next()&&copied.value(0).toInt()==0&&copied.value(1).toUInt()==903100&&
             copied.value(2).toInt()==57600000,"copied hour source, song and time remain unchanged")) return false;
  fprintf(stdout,"music rotations: 72 songs, 216 imaging selections, title/artist spacing and copied-row preservation passed\n");
  return true;
}

static bool LoadRuleEvent(RDEventLine *event,const QString &service)
{
  event->setName(service);
  return Exec(QString("insert into `EVENTS` set `NAME`='%1',"
                      "`SCHED_GROUP`='TSTRULE',`IMPORT_SOURCE`=3,"
                      "`TITLE_SEP`=-1,`ARTIST_SEP`=-1").arg(service))&&
    event->load();
}


static bool RuleExcludesTarget(const QString &service,const QString &clock,
                               const QString &column,bool same_service)
{
  if(!Exec(QString("insert into `RULE_LINES` set `CLOCK_NAME`='%1',`CODE`='RULE',"
                   "`MAX_ROW`=99,`MIN_WAIT`=0,`%2`='PREV'").arg(clock,column))) {
    return false;
  }
  if(same_service) {
    // Only the target is unused. A clock rule forces a reported reuse.
    if(!InsertHistory(service,1,902002,"safe","safe","SAFE")||
       !InsertHistory(service,2,902003,"previous","previous","PREV")) {
      return false;
    }
  }
  else {
    if(!InsertHistory("TSTOTHERH",1,902003,"previous","previous","PREV")||
       !InsertHistory(service,1,902002,"safe","safe","SAFE")) return false;
  }
  QString lock_error;
  RDSchedulerServiceLock lock(service,&lock_error);
  if(!Expect(lock.isLocked(),"rule test service lock acquires")) return false;
  RDSchedGeneration generation(service,&lock);
  RDEventLine event(NULL);
  if(!LoadRuleEvent(&event,service)) {
    return false;
  }
  QString report;
  if(!event.generateLog("TSTLOG",service,clock,&report,&generation)) return false;
  if(same_service) {
    return LastScheduledCart(service)==902002&&
      report.contains("Rotation reuse: "+service)&&
      report.contains("902002")&&report.contains("902001")&&
      report.contains("forbids RULE after PREV")&&
      report.contains("Previous cart 902003");
  }
  return LastScheduledCart(service)==902001;
}

static bool CodeWaitReport()
{
  const QString service="TSTWAIT";
  if(!Exec("insert into `RULE_LINES` set `CLOCK_NAME`='TSTWAIT',"
           "`CODE`='RULE',`MAX_ROW`=2,`MIN_WAIT`=1")||
     !InsertHistory(service,1,902002,"safe","safe","SAFE")||
     !InsertHistory(service,2,902003,"previous","previous","RULE")||
     !InsertHistory(service,3,902004,"other","other","RULE")) {
    return false;
  }
  QString error;
  RDSchedulerServiceLock lock(service,&error);
  RDSchedGeneration generation(service,&lock);
  RDEventLine event(NULL);
  if(!LoadRuleEvent(&event,service)) {
    return false;
  }
  QString report;
  if(!event.generateLog("TSTLOG",service,service,&report,&generation)||
     LastScheduledCart(service)!=902002||
     !report.contains("902001")||!report.contains("902002")||
     !report.contains("Code RULE reached the maximum of 2")||
     !report.contains("Service picks still needed: 1")||
     !report.contains("#2 902003")||!report.contains("#3 902004")) {
    return false;
  }
  report.clear();
  return event.generateLog("TSTLOG",service,service,&report,&generation)&&
    LastScheduledCart(service)==902001&&report.isEmpty();
}


static bool VoiceTrackRuleCase(int scenario)
{
  const QString service=QString("TSTVT%1").arg(scenario);
  const bool enabled=scenario!=4;
  const bool recorded=scenario==1;
  const bool intervening_cart=scenario==2;
  const bool forced=scenario==3;
  if(!Exec(QString("insert into `RULE_LINES` set `CLOCK_NAME`='%1',"
                   "`CODE`='RULE',`MAX_ROW`=99,`MIN_WAIT`=0,"
                   "`NOT_AFTER_VOICE_TRACK`=%2").arg(service).arg(enabled))||
     !Exec(QString("insert into `LOG_LINES` (`LOG_NAME`,`LINE_ID`,`COUNT`,"
                   "`TYPE`,`SOURCE`,`CART_NUMBER`,`TIME_TYPE`,`TRANS_TYPE`) "
                   "values ('%1',0,0,%2,%3,%4,0,0),('%1',1,1,1,3,0,0,0)").
           arg(service).arg(recorded ? RDLogLine::Cart : RDLogLine::Track).
           arg(recorded ? RDLogLine::Tracker : RDLogLine::Template).
           arg(recorded ? 902003 : 0))||
     (intervening_cart&&
      !Exec(QString("insert into `LOG_LINES` set `LOG_NAME`='%1',"
                    "`LINE_ID`=2,`COUNT`=2,`TYPE`=0,`SOURCE`=3,"
                    "`CART_NUMBER`=902003,`TIME_TYPE`=0,`TRANS_TYPE`=0").
            arg(service)))||
     !InsertHistory(service,1,902002,"safe","safe","SAFE")) {
    return false;
  }
  QString error;
  RDSchedulerServiceLock lock(service,&error);
  RDSchedGeneration generation(service,&lock);
  RDEventLine event(NULL);
  if(!LoadRuleEvent(&event,service)) {
    return false;
  }
  if(forced) {
    event.setHaveCode("RULE");
  }
  QString report;
  if(!event.generateLog(service,service,service,&report,&generation)) {
    return false;
  }
  if(forced) {
    return Expect(LastScheduledCart(service)==902001&&
                  report.count("Rule broken:")==1&&
                  report.contains("Voice track at log line 1")&&
                  generation.reportTotals().contains("Rule breaks: 1\n"),
                  "unavoidable voice-track rule break fills and reports");
  }
  if(enabled&&!intervening_cart) {
    return Expect(LastScheduledCart(service)==902002&&
                  report.contains("Voice track at log line 1")&&
                  generation.reportTotals().contains("Rule breaks: 0\n"),
                  "voice track filters a waiting cart past a text marker");
  }
  return Expect(LastScheduledCart(service)==902001&&report.isEmpty(),
                "disabled rule or intervening audio permits the cart");
}


static bool AirdateHistoryCase()
{
  const QDate date(2026,12,28);
  const QString service="TSTAIRDATE";
  QString error;
  if(!Exec("insert into `CART` set `NUMBER`=902180,`TYPE`=1,"
           "`GROUP_NAME`='TSTDATE',`ARTIST`='first',`TITLE`='Earlier'")||
     !Exec("insert into `CART` set `NUMBER`=902181,`TYPE`=1,"
           "`GROUP_NAME`='TSTDATE',`ARTIST`='second',`TITLE`='Later'")||
     !Exec("insert into `LOG_LINES` (`LOG_NAME`,`LINE_ID`,`COUNT`,`TYPE`,"
           "`SOURCE`,`CART_NUMBER`,`TIME_TYPE`,`TRANS_TYPE`) values "
           "('TSTBEFORE',0,0,0,2,902180,0,0),"
           "('TSTTARGET',0,0,0,2,902181,0,0),"
           "('TSTAFTER',0,0,0,2,902181,0,0)")||
     !InsertHistory(service,1,902180,"first","earlier","DATE")||
     !InsertHistory(service,2,902181,"second","later","DATE")) {
    return false;
  }
  RDSchedRotation later_rotation;
  QRandomGenerator rng(3);
  const QList<unsigned> carts={902180,902181};
  later_rotation.select("date",carts,carts,{},&rng);
  later_rotation.consume(902181);
  later_rotation.setLastSequence(2);
  if(!RDSchedRotationStore::write(service,later_rotation.serialize(),&error)) {
    return false;
  }

  RDSchedulerServiceLock lock(service,&error);
  RDSchedGeneration generation(service,&lock);
  const QMap<QDate,QString> prior={{date.addDays(-1),"TSTBEFORE"}};
  if(!Expect(generation.useAirdate(date,"TSTTARGET",prior,&error),
             "load scheduler state for an earlier airdate")||
     !Expect(generation.history().size()==1&&
             generation.history().first().cart==902180&&
             generation.nextHistoryPosition()==2&&generation.nextStackId()==3,
             "dated history excludes future selections but keeps write IDs")) {
    return false;
  }
  bool reused=false;
  const unsigned cart=generation.selectCart("date",carts,carts,&reused,&error);
  generation.ruleBroken();
  generation.rotationReused();
  generation.rotationReused();
  return Expect(cart==902181&&!reused,"airdate replay uses the earlier bag")&&
    Expect(generation.reportTotals().contains("Rule breaks: 1\n")&&
           generation.reportTotals().contains("Rotation reuse notices: 2\n"),
           "rule counts are independent of reuse diagnostics");
}


static bool GeneratedLogReplacement()
{
  const QDate date(2026,12,28);
  const QString name="TSTPUBLISH";
  QString report;
  QString error;
  if(!Exec("insert into `SERVICES` set `NAME`='TSTPUBLISH',"
           "`DESCRIPTION_TEMPLATE`='Replacement',`CHAIN_LOG`='N'")||
     !RDLog::create(name,name,date,"scheduler_generation_test",&error,
                    rda->config())||
     !Exec("insert into `CLOCKS` set `NAME`='TSTPUBLISH',"
           "`SHORT_NAME`='TPB'")||
     !Exec("insert into `SERVICE_CLOCKS` "
           "(`SERVICE_NAME`,`HOUR`,`CLOCK_NAME`) values "
           "('TSTPUBLISH',0,'TSTPUBLISH'),('TSTPUBLISH',1,'TSTMISSING')")||
     !Exec("insert into `CLOCK_LINES` set `CLOCK_NAME`='TSTPUBLISH',"
           "`EVENT_NAME`='TSTPUBLISH',`START_TIME`=0,`LENGTH`=1000")||
     !Exec("insert into `EVENTS` set `NAME`='TSTPUBLISH',"
           "`IMPORT_SOURCE`=0")||
     !Exec("insert into `EVENT_LINES` set `EVENT_NAME`='TSTPUBLISH',"
           "`TYPE`=0,`COUNT`=0,`EVENT_TYPE`=1,`CART_NUMBER`=0,"
           "`TRANS_TYPE`=0,`MARKER_COMMENT`='Replacement marker'")||
     !Exec("insert into `CART` set `NUMBER`=902190,`TYPE`=1,"
           "`GROUP_NAME`='TSTGROUP',`OWNER`='TSTPUBLISH'")) {
    return false;
  }
  RDLog saved(name);
  saved.setDescription("Original");
  const unsigned original=InsertLogLine(name,0);
  RDSvc service(name,rda->station(),rda->config());
  auto generate=[&]() {
    report.clear();
    error.clear();
    return service.generateLog(date,name,"TSTNEXT",&report,rda->user(),
                               &error);
  };
  auto original_intact=[&]() {
    QSqlQuery owner("select `OWNER` from `CART` where `NUMBER`=902190");
    return original>0&&saved.logExists()&&saved.description()=="Original"&&
      LogLineCount(name)==1&&RowExists("LOG_LINES",original)&&
      owner.next()&&owner.value(0).toString()==name;
  };
  if(!Expect(!generate()&&error.contains("TSTMISSING")&&original_intact(),
             "failed clock leaves the original log and owned cart intact")||
     !Exec("delete from `SERVICE_CLOCKS` where `SERVICE_NAME`='TSTPUBLISH'"
           " and `HOUR`=1")||
     !Exec("create trigger `test_publish_failure` before update on "
           "`LOG_LINES` for each row begin "
           "if NEW.LOG_NAME='TSTPUBLISH' and OLD.LOG_NAME like 'RDGEN-%' "
           "then signal sqlstate '45000' set message_text="
           "'fixture publish failed'; end if; end")) {
    return false;
  }
  const bool failed=!generate();
  if(!Exec("drop trigger `test_publish_failure`")||
     !Expect(failed&&error.contains("fixture publish failed")&&
             original_intact(),"failed publication restores original log")||
     !Exec("delete from `CART` where `NUMBER`=902190")) {
    return false;
  }
  if(!generate()) {
    fprintf(stderr,"Unable to publish fixture log: %s\n",
            error.toUtf8().constData());
    return false;
  }
  QSqlQuery remnants("select count(*) from `LOGS` where "
                     "`NAME` like 'RDGEN-%' or `NAME` like 'RDBAK-%'");
  return Expect(saved.logExists()&&saved.description()=="Replacement"&&
                saved.nextId()==1&&LogLineCount(name)==1&&
                !RowExists("LOG_LINES",original),
                "successful replacement publishes the completed draft")&&
    Expect(remnants.next()&&remnants.value(0).toInt()==0,
           "temporary log headers are cleaned up");
}


int main(int argc,char *argv[])
{
  QCoreApplication app(argc,argv);
  QString database;
  QString socket;
  QStringList args=app.arguments();
  for(int i=1;i<args.size();i++) {
    if(args.at(i).startsWith("--database=")) database=args.at(i).mid(11);
    else if(args.at(i).startsWith("--socket=")) socket=args.at(i).mid(9);
    else return 2;
  }
  if(database.isEmpty()||socket.isEmpty()) return 77;
  QRegularExpression fixture_name("^rivendell_test_[A-Za-z0-9_]+$");
  if(!fixture_name.match(database).hasMatch()) {
    fprintf(stderr,"scheduler_generation_test: refusing non-test database\n");
    return 2;
  }
  RDConfig config;
  config.load();
  if(!config.mysqlDbname().startsWith("rivendell_test_")) {
    fprintf(stderr,"scheduler_generation_test: rd.conf must select a test database\n");
    return 77;
  }

  QString app_error;
  rda=static_cast<RDApplication *>(new RDCoreApplication("scheduler_generation_test",
             "scheduler_generation_test","",false,NULL));
  if(!rda->open(&app_error,NULL,false,false)) {
    fprintf(stderr,"scheduler_generation_test: %s\n",app_error.toUtf8().constData());
    return 1;
  }
  QSqlDatabase db=QSqlDatabase::database();
  db.close();
  db.setHostName("localhost");
  db.setUserName("root");
  db.setPassword(QString());
  db.setDatabaseName(database);
  db.setConnectOptions("UNIX_SOCKET="+socket);
  if(!db.open()) {
    fprintf(stderr,"scheduler_generation_test: %s\n",db.lastError().text().toUtf8().constData());
    return 1;
  }

  QString rotation_error;
  if(!Expect(RDSchedRotationStore::validateTable(&rotation_error),
             "migration installed the downstream rotation table with the existing scheduler engine")||
     !Expect(TableEngine("RDX_9F3A2D71_SCHED_ROTATION")==TableEngine("STACK_LINES"),
             "rotation table uses the existing history storage engine")) return 1;
  if(!Exec("delete from `RDX_9F3A2D71_SCHED_ROTATION` where `SERVICE_NAME` like 'TST%'")) return 1;

  if(!Exec("delete from `STACK_SCHED_CODES` where `STACK_LINES_ID` in (select `ID` from `STACK_LINES` where `SERVICE_NAME` like 'TST%')")||
     !Exec("delete from `STACK_LINES` where `SERVICE_NAME` like 'TST%'")||
     !Exec("delete from `SERVICES` where `NAME` like 'TST%'")||
     !Exec("delete from `CLOCKS` where `NAME` like 'TST%'")||
     !Exec("delete from `EVENTS` where `NAME` like 'TST%'")||
     !Exec("delete from `LOG_LINES` where `LOG_NAME` like 'TST%'")||
     !Exec("delete from `LOGS` where `NAME` like 'TST%'")||
     !Exec("delete from `CART_SCHED_CODES` where `CART_NUMBER` between 900000 and 902100")||
     !Exec("delete from `CART` where `NUMBER` between 900000 and 902100")||
     !Exec("delete from `RULE_LINES` where `CLOCK_NAME` like 'TST%'")||
     !Exec("delete from `CART_SCHED_CODES` where `CART_NUMBER` between 902001 and 902003")||
     !Exec("delete from `CART` where `NUMBER` between 902001 and 902003")) return 1;
  if(!Exec("delete from `CART_SCHED_CODES` where `CART_NUMBER` between 903000 and 903199")||
     !Exec("delete from `CART` where `NUMBER` between 903000 and 903199")) return 1;

  for(unsigned i=0;i<2000;i++) {
    if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,`GROUP_NAME`='TSTGROUP',`ARTIST`='artist%2',`TITLE`='title%2'").arg(900000+i).arg(i))) return 1;
    if(!Exec(QString("insert into `CART_SCHED_CODES` set `CART_NUMBER`=%1,`SCHED_CODE`='TSTCODE'").arg(900000+i))) return 1;
  }
  if(!Exec("insert into `RULE_LINES` set `CLOCK_NAME`='TSTCLOCK',`CODE`='TSTCODE',`MAX_ROW`=2,`MIN_WAIT`=3,`NOT_AFTER`='PREV',`OR_AFTER`='ALT',`OR_AFTER_II`='ALT2'")) return 1;
  if(!Exec("insert into `CART` set `NUMBER`=902001,`TYPE`=1,`GROUP_NAME`='TSTRULE',`ARTIST`='target',`TITLE`='target'")||
     !Exec("insert into `CART` set `NUMBER`=902002,`TYPE`=1,`GROUP_NAME`='TSTRULE',`ARTIST`='safe',`TITLE`='safe'")||
     !Exec("insert into `CART` set `NUMBER`=902003,`TYPE`=1,`GROUP_NAME`='TSTHIST',`ARTIST`='previous',`TITLE`='previous'")||
     !Exec("insert into `CART_SCHED_CODES` set `CART_NUMBER`=902001,`SCHED_CODE`='RULE'")||
     !Exec("insert into `CART_SCHED_CODES` set `CART_NUMBER`=902002,`SCHED_CODE`='SAFE'")||
     !Exec("insert into `CART_SCHED_CODES` set `CART_NUMBER`=902003,`SCHED_CODE`='PREV'")) return 1;

  for(int scenario=0;scenario<6;scenario++) {
    if(!ScopedSeparationCase(scenario,scenario>=3)) {
      return 1;
    }
  }
  if(!AirdateHistoryCase()||!GeneratedLogReplacement()) return 1;
  for(int scenario=0;scenario<5;scenario++) {
    if(!VoiceTrackRuleCase(scenario)) return 1;
  }
  RDSchedGeneration::setTestSeed(17);
  for(unsigned i=0;i<3;i++) {
    const QString artist=i==0 ? "Amy Grant" : i==1 ? "fillerartist" : "safeartist";
    const QString title=i==0 ? "Baby, Baby" : i==1 ? "fillertitle" : "safetitle";
    if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,`GROUP_NAME`='MUSIC',"
                     "`ARTIST`='%2',`TITLE`='%3'").arg(903000+i).arg(artist,title))||
       !Exec(QString("insert into `CART_SCHED_CODES` set `CART_NUMBER`=%1,`SCHED_CODE`='TSTMUS'").arg(903000+i))) return 1;
  }
  if(!Expect(MusicSeparationCase("TSTMUSTTL",false),"music title separation regression")||
     !Exec("delete from `CART_SCHED_CODES` where `CART_NUMBER`=903003")||
     !Exec("delete from `CART` where `NUMBER`=903003")||
     !Expect(MusicSeparationCase("TSTMUSART",true),"music artist separation regression")||
     !Expect(MusicRotationCycles(),"music spacing across multiple rotations")) return 1;
  RDSchedGeneration::setTestSeed(17);
  // A permanently banned seasonal song must not prevent later reshuffles.
  for(unsigned i=0;i<11;i++) {
    if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,"
                     "`GROUP_NAME`='TSTSTATIC',`ARTIST`='static%2',`TITLE`='static%2'").arg(902010+i).arg(i))) return 1;
  }
  if(!Exec("insert into `CART_SCHED_CODES` set `CART_NUMBER`=902020,`SCHED_CODE`='BAN'")||
     !Exec("insert into `RULE_LINES` set `CLOCK_NAME`='TSTSTATIC',`CODE`='BAN',`MAX_ROW`=0,`MIN_WAIT`=0")||
     !Exec("insert into `RULE_LINES` set `CLOCK_NAME`='TSTOTHER',`CODE`='BAN',`MAX_ROW`=0,`MIN_WAIT`=0")||
     !Exec("insert into `RULE_LINES` set `CLOCK_NAME`='TSTOTHER',`CODE`='UNUSED',`MAX_ROW`=0,`MIN_WAIT`=0")||
     !Exec("insert into `EVENTS` set `NAME`='TSTSTATIC',`SCHED_GROUP`='TSTSTATIC',`ARTIST_SEP`=-1,`TITLE_SEP`=-1")) return 1;
  RDSchedulerServiceLock static_lock("TSTSTATIC",&rotation_error);
  RDSchedGeneration static_generation("TSTSTATIC",&static_lock);
  RDEventLine static_event(NULL);
  static_event.setName("TSTSTATIC");
  if(!Expect(static_event.load(),"static-exclusion event loads")) return 1;
  static_event.setImportSource(RDEventLine::Scheduler);
  QString static_report;
  QList<unsigned> previous_static;
  for(int round=0;round<4;round++) {
    QList<unsigned> selected;
    QSet<unsigned> distinct;
    for(int i=0;i<10;i++) {
      if(!Expect(static_event.generateLog("TSTSTATICLOG","TSTSTATIC",i%2==0 ? "TSTSTATIC" : "TSTOTHER",
                                          &static_report,&static_generation),
                 "permanent-exclusion rotation generates")) return 1;
      unsigned cart=static_generation.history().last().cart;
      if(!Expect(cart!=902020&&!distinct.contains(cart),
                 "permanent bans stay excluded and allowed carts do not repeat in a round")) return 1;
      distinct.insert(cart);
      selected << cart;
    }
    if(round>0&&!Expect(selected!=previous_static,"permanent ban does not lock later rounds into oldest-first order")) return 1;
    previous_static=selected;
  }
  if(!Expect(static_report.isEmpty(),"permanent exclusion does not trigger endless rotation-reuse warnings")) return 1;
  QByteArray static_state;
  bool static_exists=false;
  if(!Expect(RDSchedRotationStore::read("TSTSTATIC",&static_state,&static_exists,&rotation_error)&&
             static_exists&&QJsonDocument::fromJson(static_state).object().value("pools").toArray().size()==1,
             "irrelevant clock bans share one persistent rotation")) return 1;
  // Preserve the existing exceptional rule relaxation when separation leaves
  // only the normally banned cart available.
  static_event.setTitleSep(10);
  if(!Expect(static_event.generateLog("TSTSTATICLOG","TSTSTATIC","TSTSTATIC",
                                      &static_report,&static_generation)&&
             static_generation.history().last().cart==902020&&
             static_report.contains("Rule broken:"),
             "reported static-rule relaxation remains schedulable without poisoning the normal bag")) return 1;

  // Several permanent bans can together exclude every cart. Such an event
  // must use only the reported relaxed pool, regardless of rule order.
  for(unsigned i=0;i<2;i++) {
    const QString code=i==0 ? "BAN_A" : "BAN_B";
    if(!Exec(QString("insert into `CART` set `NUMBER`=%1,`TYPE`=1,"
                     "`GROUP_NAME`='TSTALLBAN',`ARTIST`='allban%2',`TITLE`='allban%2'").arg(902030+i).arg(i))||
       !Exec(QString("insert into `CART_SCHED_CODES` set `CART_NUMBER`=%1,`SCHED_CODE`='%2'").arg(902030+i).arg(code))||
       !Exec(QString("insert into `RULE_LINES` set `CLOCK_NAME`='TSTALLBAN',`CODE`='%1',`MAX_ROW`=0,`MIN_WAIT`=0").arg(code))) return 1;
  }
  if(!Exec("insert into `EVENTS` set `NAME`='TSTALLBAN',`SCHED_GROUP`='TSTALLBAN',`ARTIST_SEP`=-1,`TITLE_SEP`=-1")) return 1;
  RDSchedulerServiceLock all_banned_lock("TSTALLBAN",&rotation_error);
  RDSchedGeneration all_banned_generation("TSTALLBAN",&all_banned_lock);
  RDEventLine all_banned_event(NULL);
  all_banned_event.setName("TSTALLBAN");
  if(!Expect(all_banned_event.load(),"all-banned event loads")) return 1;
  all_banned_event.setImportSource(RDEventLine::Scheduler);
  QString all_banned_report;
  if(!Expect(all_banned_event.generateLog("TSTALLBAN","TSTALLBAN","TSTALLBAN",
                                          &all_banned_report,&all_banned_generation)&&
             all_banned_report.contains("Rule broken:"),
             "combined permanent exclusions use reported rule relaxation")) return 1;
  QByteArray all_banned_state;
  bool all_banned_exists=false;
  if(!Expect(RDSchedRotationStore::read("TSTALLBAN",&all_banned_state,
                                       &all_banned_exists,&rotation_error)&&
             all_banned_exists&&all_banned_state.contains("relaxed permanent exclusions"),
             "combined permanent bans never create a normal rotation containing banned carts")) return 1;

  QString generation_lock_error;
  RDSchedulerServiceLock generation_lock("TSTA",&generation_lock_error);
  if(!Expect(generation_lock.isLocked(),"actual generation service lock acquires")) return 1;
  RDSchedGeneration generation("TSTA",&generation_lock);
  if(!Expect(generation.isReady(NULL),"context loads")||
     !Expect(generation.carts("TSTGROUP").size()==2000,"all eligible carts load")||
     !Expect(generation.rules("TSTCLOCK").size()==1,"clock rules load")) return 1;
  RDEventLine event(NULL);
  event.setImportSource(RDEventLine::Scheduler);
  event.setSchedGroup("TSTGROUP");
  QString report;
  for(int i=0;i<2000;i++) {
    if(!Expect(event.generateLog("TSTLOG","TSTA","TSTACTUAL",&report,&generation),"actual scheduler event generates")) return 1;
  }
  QSqlQuery coverage;
  if(!Expect(coverage.exec("select count(distinct `CART`) from `STACK_LINES` where `SERVICE_NAME`='TSTA'")&&coverage.next()&&coverage.value(0).toInt()==2000,"every equally eligible cart is used before repetition")) return 1;

  QList<unsigned> previous_round;
  for(int i=0;i<generation.history().size();i++) previous_round << generation.history().at(i).cart;
  if(!Exec("insert into `SERVICES` set `NAME`='TSTA'")) return 1;
  for(int round=1;round<3;round++) {
    QList<unsigned> this_round;
    // Restart and perform actual maintenance partway through each round.
    for(int batch=0;batch<2;batch++) {
      // Each real process gets fresh entropy. Use distinct reproducible seeds
      // for those simulated processes, rather than restarting the same stream.
      RDSchedGeneration::setTestSeed(17+131*round+batch);
      RDSchedGeneration resumed("TSTA",&generation_lock);
      if(!Expect(resumed.isReady(&rotation_error),"shuffled round resumes after restart")) return 1;
      const int length=batch==0 ? 743 : 1257;
      for(int i=0;i<length;i++) {
        if(!Expect(event.generateLog("TSTLOG","TSTA","TSTACTUAL",&report,&resumed),
                   "later shuffled rotation generates through real event path")) return 1;
        this_round << resumed.history().last().cart;
      }
      if(batch==0&&!Expect(RDSchedHistoryRetention::purge(&rotation_error),
                           "maintenance preserves unfinished shuffled rotation")) return 1;
    }
    QSet<unsigned> distinct(this_round.begin(),this_round.end());
    int changed_positions=0;
    for(int i=0;i<this_round.size();i++) if(this_round.at(i)!=previous_round.at(i)) changed_positions++;
    fprintf(stdout,"rotation %d: %d unique carts, %d changed positions\n",
            round+1,distinct.size(),changed_positions);
    if(!Expect(distinct.size()==2000,"each later rotation uses every cart exactly once")||
       !Expect(changed_positions>1800,"later rotation is reshuffled rather than repeating prior order")||
       !Expect(this_round.first()!=previous_round.last(),"cycle boundary does not immediately repeat a cart")) return 1;
    previous_round=this_round;
  }
  if(!Expect(report.isEmpty(),"unrestricted rotations require no rule relaxation or forced reuse")) return 1;

  QString released_lock_error;
  RDSchedulerServiceLock released_lock("TSTRELEASE",&released_lock_error);
  if(!Expect(released_lock.isLocked(),"released-lock test service lock acquires")) return 1;
  RDSchedGeneration released("TSTRELEASE",&released_lock);
  if(!Expect(released.carts("TSTGROUP").size()==2000,"released-lock context caches carts before reconnect")) return 1;
  int released_log_lines=LogLineCount("TSTLOG");
  db.close();
  if(!Expect(db.open(),"released-lock test reconnects fixture connection")) return 1;
  RDEventLine released_event(NULL);
  released_event.setImportSource(RDEventLine::Scheduler);
  released_event.setSchedGroup("TSTGROUP");
  if(!Expect(!released_event.generateLog("TSTLOG","TSTRELEASE","TSTACTUAL",&report,&released),"released advisory lock aborts scheduling")||
     !Expect(LogLineCount("TSTLOG")==released_log_lines,"released advisory lock prevents log writes")||
     !Expect(released.history().isEmpty(),"released advisory lock does not update in-memory history")) return 1;

  RDSchedGeneration unlocked("TSTUNLOCK");
  int unlocked_history=unlocked.history().size();
  RDEventLine unlocked_event(NULL);
  unlocked_event.setImportSource(RDEventLine::Scheduler);
  unlocked_event.setSchedGroup("TSTGROUP");
  int unlocked_log_lines=LogLineCount("TSTLOG");
  if(!Expect(!unlocked_event.generateLog("TSTLOG","TSTUNLOCK","TSTACTUAL",&report,&unlocked),"scheduler rejects writes without a service lock")||
     !Expect(unlocked.history().size()==unlocked_history,"failed scheduler write does not update in-memory history")||
     !Expect(LogLineCount("TSTLOG")==unlocked_log_lines,"scheduler rejects an unlocked event before inserting a log line")) return 1;

  QString mismatch_lock_error;
  RDSchedulerServiceLock mismatch_lock("TSTMISLOCK",&mismatch_lock_error);
  if(!Expect(mismatch_lock.isLocked(),"mismatched-lock test service lock acquires")) return 1;
  RDSchedGeneration mismatched("TSTMISGEN",&mismatch_lock);
  int mismatched_history=mismatched.history().size();
  int mismatched_log_lines=LogLineCount("TSTLOG");
  RDEventLine mismatched_event(NULL);
  mismatched_event.setImportSource(RDEventLine::Scheduler);
  mismatched_event.setSchedGroup("TSTGROUP");
  if(!Expect(!mismatch_lock.protects("TSTMISGEN"),"mismatched lock does not claim another service")||
     !Expect(!mismatched.canWrite(&mismatch_lock_error),"mismatched service lock rejects writes")||
     !Expect(!mismatched_event.generateLog("TSTLOG","TSTMISGEN","TSTACTUAL",&report,&mismatched),"mismatched service lock aborts scheduling")||
     !Expect(mismatched.history().size()==mismatched_history,"mismatched service lock does not update history")||
     !Expect(LogLineCount("TSTLOG")==mismatched_log_lines,"mismatched service lock cannot write a log line")) return 1;

  if(!Expect(CodeWaitReport(),"explain a code wait and resume")) {
    return 1;
  }
  if(!Expect(RuleExcludesTarget("TSTNOTA","TSTNOTA","NOT_AFTER",true),"NOT_AFTER excludes the target cart after matching same-service history")||
     !Expect(RuleExcludesTarget("TSTORAFTER","TSTORAFTER","OR_AFTER",true),"OR_AFTER excludes the target cart after matching same-service history")||
     !Expect(RuleExcludesTarget("TSTORA2","TSTORA2","OR_AFTER_II",true),"OR_AFTER_II excludes the target cart after matching same-service history")||
     !Expect(RuleExcludesTarget("TSTISOL","TSTISOL","OR_AFTER",false),"OR_AFTER ignores matching history from another service")) return 1;

  QList<unsigned> candidates;
  for(unsigned i=0;i<2000;i++) candidates.push_back(900000+i);

  if(!Exec("insert into `CART` set `NUMBER`=902000,`TYPE`=1,`GROUP_NAME`='TSTGROUP',`ARTIST`='new',`TITLE`='new'")) return 1;
  if(!Expect(generation.carts("TSTGROUP").size()==2000,"generation keeps eligibility snapshot")||
     !Expect(RDSchedGeneration("TSTNEW").carts("TSTGROUP").size()==2001,"next generation observes new eligibility")) return 1;

  if(!Exec("insert into `STACK_LINES` set `SERVICE_NAME`='TSTRESTART',`SCHED_STACK_ID`=1,`CART`=900000,`ARTIST`='artist0',`TITLE`='title0'" )||
     !Exec("insert into `STACK_LINES` set `SERVICE_NAME`='TSTOTHER',`SCHED_STACK_ID`=50,`CART`=900001,`ARTIST`='artist1',`TITLE`='title1'")) return 1;
  RDSchedulerServiceLock restart_lock("TSTRESTART",&rotation_error);
  RDSchedGeneration restarted("TSTRESTART",&restart_lock);
  QList<unsigned> restart_candidates; restart_candidates << 900000 << 900001;
  bool reused=false;
  if(!Expect(restarted.selectCart("restart",restart_candidates,restart_candidates,&reused,&rotation_error)==900001,"restart retains only same-service history")) return 1;

  // Simulate interruption after MyISAM history insertion but before the
  // shuffle checkpoint. A restarted process must consume that selection.
  RDSchedulerServiceLock recovery_lock("TSTRECOVER",&rotation_error);
  RDSchedGeneration before_crash("TSTRECOVER",&recovery_lock);
  unsigned interrupted_cart=before_crash.selectCart("recovery",restart_candidates,
                                      restart_candidates,&reused,&rotation_error);
  if(!Expect(interrupted_cart!=0,"recovery test persists prepared bag")||
     !InsertHistory("TSTRECOVER",1,interrupted_cart,"recovery","recovery","TSTCODE")) return 1;
  RDSchedGeneration after_crash("TSTRECOVER",&recovery_lock);
  unsigned recovered_cart=after_crash.selectCart("recovery",restart_candidates,
                                      restart_candidates,&reused,&rotation_error);
  if(!Expect(after_crash.isReady(&rotation_error)&&after_crash.nextStackId()==2,
             "restart replays history beyond last committed shuffle checkpoint")||
     !Expect(recovered_cart!=0&&recovered_cart!=interrupted_cart,
             "recovered rotation does not repeat the interrupted selection")) return 1;

  RDSchedulerServiceLock gap_lock("TSTGAP",&rotation_error);
  RDSchedGeneration before_gap("TSTGAP",&gap_lock);
  if(!Expect(before_gap.selectCart("gap",restart_candidates,restart_candidates,
                                   &reused,&rotation_error)!=0,
             "gap test saves initial state")||
     !InsertHistory("TSTGAP",2,900000,"gap","gap","TSTCODE")) return 1;
  RDSchedGeneration after_gap("TSTGAP",&gap_lock);
  if(!Expect(!after_gap.isReady(&rotation_error),
             "missing recovery history aborts instead of silently resetting rotation")) return 1;

  RDSchedulerServiceLock duplicate_lock("TSTDUPSEQ",&rotation_error);
  RDSchedGeneration before_duplicate("TSTDUPSEQ",&duplicate_lock);
  if(!Expect(before_duplicate.selectCart("duplicate",restart_candidates,restart_candidates,
                                         &reused,&rotation_error)!=0,
             "duplicate sequence test saves prepared state")||
     !InsertHistory("TSTDUPSEQ",1,900000,"dup1","dup1","TSTCODE")||
     !InsertHistory("TSTDUPSEQ",1,900001,"dup2","dup2","TSTCODE")) return 1;
  RDSchedGeneration after_duplicate("TSTDUPSEQ",&duplicate_lock);
  if(!Expect(!after_duplicate.isReady(&rotation_error),
             "duplicate history sequences after checkpoint abort recovery")) return 1;

  RDSchedulerServiceLock checkpoint_prepare_lock("TSTCHECK",&rotation_error);
  RDSchedGeneration checkpoint_prepare("TSTCHECK",&checkpoint_prepare_lock);
  unsigned checkpoint_cart=checkpoint_prepare.selectCart("checkpoint",restart_candidates,
                                  restart_candidates,&reused,&rotation_error);
  if(!Expect(checkpoint_cart!=0,"checkpoint failure fixture saves prepared rotation")) return 1;
  {
    RestrictedSchedulerUser checkpoint_user;
    if(!Expect(checkpoint_user.create(database,socket,&rotation_error,true,false),
               "checkpoint test grants history writes but denies rotation writes")||
       !Expect(checkpoint_user.useDefaultConnection(db,&rotation_error),
               "checkpoint test connects as restricted account")) return 1;
    RDSchedulerServiceLock checkpoint_lock("TSTCHECK",&rotation_error);
    RDSchedGeneration checkpoint_generation("TSTCHECK",&checkpoint_lock);
    if(!Exec(QString("insert into `STACK_LINES` set `SERVICE_NAME`='TSTCHECK',"
                     "`SCHED_STACK_ID`=1,`CART`=%1,`ARTIST`='check',`TITLE`='check'").arg(checkpoint_cart))) return 1;
    bool checkpoint_result=checkpoint_generation.record(checkpoint_cart,"check","check",
                                                          QStringList(),&rotation_error);
    if(!Expect(!checkpoint_result,"denied post-history checkpoint aborts generation")||
       !Expect(checkpoint_generation.history().isEmpty()&&checkpoint_generation.nextStackId()==1,
               "failed checkpoint does not advance in-memory history")||
       !Expect(!checkpoint_generation.isReady(NULL),"failed checkpoint context cannot continue")||
       !Expect(checkpoint_user.restoreDefaultConnection(),"checkpoint fixture restores root")) return 1;
  }
  RDSchedulerServiceLock checkpoint_recovery_lock("TSTCHECK",&rotation_error);
  RDSchedGeneration checkpoint_recovery("TSTCHECK",&checkpoint_recovery_lock);
  unsigned checkpoint_next=checkpoint_recovery.selectCart("checkpoint",restart_candidates,
                                  restart_candidates,&reused,&rotation_error);
  if(!Expect(checkpoint_recovery.isReady(&rotation_error)&&checkpoint_next!=0&&
             checkpoint_next!=checkpoint_cart&&ServiceStackCount("TSTCHECK")==1,
             "restart recovers persisted selection after denied checkpoint write")) return 1;

  RDSchedRotation ahead;
  ahead.setLastSequence(99);
  if(!RDSchedRotationStore::write("TSTAHEAD",ahead.serialize(),&rotation_error)) return 1;
  RDSchedGeneration ahead_generation("TSTAHEAD");
  if(!Expect(!ahead_generation.isReady(&rotation_error),
             "checkpoint ahead of restored history is rejected")) return 1;
  if(!Exec("insert into `RDX_9F3A2D71_SCHED_ROTATION` set `SERVICE_NAME`='TSTFORMAT',`FORMAT_VERSION`=2,`STATE_JSON`='{}'")) return 1;
  RDSchedGeneration wrong_format("TSTFORMAT");
  if(!Expect(!wrong_format.isReady(&rotation_error),"unknown downstream format is rejected")) return 1;
  if(!Exec("insert into `SERVICES` set `NAME`='TSTFORMAT'")||
     !RDLog::create("TSTPROTECT","TSTFORMAT",QDate(2026,9,28),
                    "scheduler_generation_test",&rotation_error,rda->config())) return 1;
  unsigned protected_rotation_log=InsertLogLine("TSTPROTECT",0);
  RDSvc protected_service("TSTFORMAT",rda->station(),rda->config());
  QString protected_report;
  if(!Expect(!protected_service.generateLog(QDate(2026,9,28),"TSTPROTECT","TSTNEXT",
                                            &protected_report,rda->user(),&rotation_error),
             "invalid shuffle state prevents service log replacement")||
     !Expect(protected_rotation_log>0&&RowExists("LOG_LINES",protected_rotation_log),
             "shuffle preflight preserves the existing log")) return 1;

  RDSchedRotation removed_service;
  removed_service.setLastSequence(1);
  if(!Exec("insert into `SERVICES` set `NAME`='TSTREMOVE'")||
     !InsertHistory("TSTREMOVE",1,900000,"remove","remove","TSTCODE")||
     !RDSchedRotationStore::write("TSTREMOVE",removed_service.serialize(),&rotation_error)) return 1;
  RDSvc::remove("TSTREMOVE");
  QByteArray removed_state;
  bool state_exists=true;
  if(!Expect(RDSchedRotationStore::read("TSTREMOVE",&removed_state,&state_exists,&rotation_error)&&
             !state_exists&&ServiceStackCount("TSTREMOVE")==0,
             "explicit service removal clears its history and rotation state")) return 1;

  QString lock_error;
  RDSchedulerServiceLock lock("TSTLOCK",&lock_error);
  if(!Expect(lock.isLocked(),"first service lock acquires")) return 1;
  QSqlDatabase other=QSqlDatabase::addDatabase("QMYSQL","scheduler_lock_test");
  other.setHostName("localhost"); other.setUserName("root"); other.setDatabaseName(database); other.setConnectOptions("UNIX_SOCKET="+socket);
  if(!Expect(other.open(),"second database connection opens")) return 1;
  QSqlQuery lock_query(other);
  if(!Expect(lock_query.exec("select GET_LOCK('RDScheduler:TSTLOCK',0)")&&lock_query.next()&&lock_query.value(0).toInt()==0,"second connection observes service lock contention")) return 1;

  unsigned protected_log_id=InsertLogLine("TSTCLEANLOG",77);
  unsigned owned_log_id=InsertLogLine("TSTCLEANLOG",78);
  if(!Expect(protected_log_id>0&&owned_log_id>0,"cleanup test creates distinct exact-ID rows")) return 1;
  unsigned collision_log_id=InsertLogLine("TSTCOLLIDE",79);
  bool collision_ok=true;
  QString collision_error;
  RDSchedGeneration::insertNoReconnect(
    "insert into `LOG_LINES` set `LOG_NAME`='TSTCOLLIDE',`LINE_ID`=79,"
    "`COUNT`=79,`TYPE`=0,`SOURCE`=0,`START_TIME`=0,`GRACE_TIME`=-1,"
    "`CART_NUMBER`=0,`TIME_TYPE`=0,`TRANS_TYPE`=0,`EVENT_LENGTH`=0",
    &collision_ok,&collision_error);
  if(!Expect(collision_log_id>0&&!collision_ok,
             "duplicate LOG_LINES insert fails")||
     !Expect(RowExists("LOG_LINES",collision_log_id)&&LogLineCount("TSTCOLLIDE")==1,
             "duplicate LOG_LINES insert preserves the pre-existing row")) return 1;
  if(!InsertHistory("TSTCLEAN",1,902001,"target","target","RULE")||
     !InsertHistory("TSTOTHER",1,902002,"safe","safe","SAFE")) return 1;
  QSqlQuery cleanup_rows;
  if(!Expect(cleanup_rows.exec("select `ID` from `STACK_LINES` where `SERVICE_NAME`='TSTCLEAN' order by `ID` desc limit 1")&&cleanup_rows.next(),"cleanup test finds owned stack row")) return 1;
  unsigned owned_stack_id=cleanup_rows.value(0).toUInt();
  if(!Expect(cleanup_rows.exec("select `ID` from `STACK_LINES` where `SERVICE_NAME`='TSTOTHER' order by `ID` desc limit 1")&&cleanup_rows.next(),"cleanup test finds unrelated stack row")) return 1;
  unsigned unrelated_stack_id=cleanup_rows.value(0).toUInt();
  QString cleanup_lock_error;
  RDSchedulerServiceLock cleanup_lock("TSTCLEAN",&cleanup_lock_error);
  if(!Expect(cleanup_lock.isLocked(),"cleanup test service lock acquires")) return 1;
  RDSchedGeneration cleanup_generation("TSTCLEAN",&cleanup_lock);
  QString wrong_service_error;
  if(!Expect(!cleanup_generation.cleanupPartialWrite(0,unrelated_stack_id,
                                                      &wrong_service_error),
             "wrong-service parent ID aborts cleanup")||
     !Expect(RowExists("STACK_LINES",unrelated_stack_id)&&
             StackCodeCount(unrelated_stack_id)==1,
             "wrong-service parent ID preserves unrelated child code")) return 1;
  QString cleanup_error;
  if(!Expect(cleanup_generation.cleanupPartialWrite(owned_log_id,owned_stack_id,&cleanup_error),"cleanup removes exact owned rows")||
     !Expect(RowExists("LOG_LINES",protected_log_id),"cleanup preserves pre-existing same-log same-count row")||
     !Expect(!RowExists("LOG_LINES",owned_log_id)&&!RowExists("STACK_LINES",owned_stack_id),"cleanup removes only exact owned parent rows")||
     !Expect(StackCodeCount(owned_stack_id)==0,"cleanup removes child codes with the owned stack row")||
     !Expect(RowExists("STACK_LINES",unrelated_stack_id)&&StackCodeCount(unrelated_stack_id)==1,"cleanup preserves unrelated service history and child code")) return 1;

  if(!InsertHistory("TSTDENY",1,900001,"safe","safe","DENY")) return 1;
  unsigned denied_stack_id=StackRowId("TSTDENY",1);
  if(!Expect(denied_stack_id>0&&StackCodeCount(denied_stack_id)==1,
             "denied-parent-delete test creates exact parent and child rows")) return 1;
  {
    RestrictedSchedulerUser denied_user;
    QString denied_error;
    if(!Expect(denied_user.create(database,socket,&denied_error,false),
               "fixture creates read-only-parent cleanup account")||
       !Expect(denied_user.useDefaultConnection(db,&denied_error),
               "fixture reconnects as read-only-parent cleanup account")) return 1;
    RDSchedulerServiceLock denied_lock("TSTDENY",&denied_error);
    if(!Expect(denied_lock.isLocked(),"denied-parent-delete lock acquires")) return 1;
    RDSchedGeneration denied_generation("TSTDENY",&denied_lock);
    RDEventLine denied_event(NULL);
    denied_event.setImportSource(RDEventLine::Scheduler);
    denied_event.setSchedGroup("TSTGROUP");
    QString denied_report;
    if(!Expect(!denied_event.generateLog("TSTDENYLOG","TSTDENY","TSTACTUAL",
                                         &denied_report,&denied_generation),
               "denied shuffle writes abort generation before MyISAM writes")||
       !Expect(LogLineCount("TSTDENYLOG")==0&&ServiceStackCount("TSTDENY")==1,
               "denied shuffle preparation leaves log and history unchanged")) return 1;
    // A separate context allows the independent denied-parent cleanup test.
    RDSchedGeneration denied_cleanup_generation("TSTDENY",&denied_lock);
    bool denied_cleanup=denied_cleanup_generation.cleanupPartialWrite(0,denied_stack_id,
                                                               &denied_error);
    bool restored_root=denied_user.restoreDefaultConnection();
    if(!Expect(!denied_cleanup,"denied parent delete aborts cleanup")||
       !Expect(restored_root,"denied-parent-delete fixture restores root connection")||
       !Expect(RowExists("STACK_LINES",denied_stack_id)&&
               StackCodeCount(denied_stack_id)==1,
               "denied parent delete preserves the parent and child code")) return 1;
  }

  if(!Expect(TableEngine("STACK_LINES")=="MyISAM","failure path runs against MyISAM scheduler history")) return 1;
  if(!Exec("insert into `CART` set `NUMBER`=902004,`TYPE`=1,`GROUP_NAME`='TSTFAIL',`ARTIST`='failure',`TITLE`='failure'")||
     !Exec("insert into `CART_SCHED_CODES` set `CART_NUMBER`=902004,`SCHED_CODE`='FAILCODE'")) return 1;
  RestrictedSchedulerUser restricted_user;
  QString restricted_error;
  if(!Expect(restricted_user.create(database,socket,&restricted_error),"fixture creates restricted scheduler account")||
     !Expect(restricted_user.useDefaultConnection(db,&restricted_error),"fixture reconnects as restricted scheduler account")) return 1;
  QString failed_lock_error;
  RDSchedulerServiceLock failed_lock("TSTFAIL",&failed_lock_error);
  if(!Expect(failed_lock.isLocked(),"failed-code test service lock acquires")) return 1;
  RDSchedGeneration failed_generation("TSTFAIL",&failed_lock);
  RDEventLine failed_event(NULL);
  failed_event.setImportSource(RDEventLine::Scheduler);
  failed_event.setSchedGroup("TSTFAIL");
  QString failed_report;
  bool failed_event_result=failed_event.generateLog("TSTFAILLOG","TSTFAIL","TSTFAIL",&failed_report,&failed_generation);
  bool restored_root=restricted_user.restoreDefaultConnection();
  if(!Expect(!failed_event_result,"MyISAM code insert failure aborts generation")||
     !Expect(restored_root,"failure fixture restores the root database connection")||
     !Expect(LogLineCount("TSTFAILLOG")==0&&ServiceStackCount("TSTFAIL")==0,"MyISAM code insert failure removes exact parent rows")||
     !Expect(failed_generation.history().isEmpty(),"MyISAM code insert failure does not update in-memory history")) return 1;

  int purge_window=PurgeRecentWindow();
  if(!Expect(purge_window>0,"purge test reads the effective retention window")) return 1;
  int newest_stack_id=purge_window+5;
  int first_recent_stack_id=newest_stack_id-purge_window+1;
  int middle_recent_stack_id=first_recent_stack_id+purge_window/2;
  int batch_newest_stack_id=purge_window+506;
  if(!Exec("insert into `SERVICES` set `NAME`='TSTPURGE'")||
     !Exec("insert into `SERVICES` set `NAME`='TSTLOCKED'")||
     !Exec("insert into `SERVICES` set `NAME`='TSTBATCH'")||
     !InsertHistory("TSTPURGE",1,900000,"artist0","title0","OLD")||
     !InsertHistory("TSTPURGE",2,900000,"artist0","title0","LATEST")||
     !InsertHistory("TSTPURGE",3,900001,"artist1","title1","OTHER")||
     !InsertHistory("TSTPURGE",4,0,"removed","removed","REMOVED")||
     !InsertHistory("TSTPURGE",first_recent_stack_id,900002,"artist2","title2","RECENT")||
     !InsertHistory("TSTPURGE",middle_recent_stack_id,900004,"artist4","title4","MIDDLE")||
     !InsertHistory("TSTPURGE",newest_stack_id,900003,"artist3","title3","NEWEST")||
     !InsertHistory("TSTLOCKED",1,900000,"artist0","title0","OLD")||
     !InsertHistory("TSTLOCKED",2,900000,"artist0","title0","LATEST")||
     !InsertHistory("TSTLOCKED",newest_stack_id,900003,"artist3","title3","NEWEST")) return 1;
  for(int i=1;i<=502;i++) {
    if(!InsertHistory("TSTBATCH",i,900005,"batch","batch",
                      QString("B%1").arg(i,4,10,QChar('0')))) return 1;
  }
  if(!InsertHistory("TSTBATCH",batch_newest_stack_id,900006,"batch-new",
                    "batch-new","BNEW")) return 1;
  unsigned old_duplicate_id=StackRowId("TSTPURGE",1);
  unsigned latest_cart_id=StackRowId("TSTPURGE",2);
  unsigned second_latest_cart_id=StackRowId("TSTPURGE",3);
  unsigned removed_cart_id=StackRowId("TSTPURGE",4);
  unsigned first_recent_id=StackRowId("TSTPURGE",first_recent_stack_id);
  unsigned middle_recent_id=StackRowId("TSTPURGE",middle_recent_stack_id);
  unsigned newest_id=StackRowId("TSTPURGE",newest_stack_id);
  unsigned locked_old_duplicate_id=StackRowId("TSTLOCKED",1);
  if(!Expect(old_duplicate_id>0&&latest_cart_id>0&&second_latest_cart_id>0&&
             removed_cart_id>0&&first_recent_id>0&&newest_id>0&&
             middle_recent_id>0&&locked_old_duplicate_id>0,
             "purge test records exact scheduler history IDs")) return 1;
  if(!Expect(lock_query.exec("select GET_LOCK('RDScheduler:TSTLOCKED',0)")&&
             lock_query.next()&&lock_query.value(0).toInt()==1,
             "second connection locks service before maintenance")) return 1;
  QString purge_error;
  bool purge_result=RDSchedHistoryRetention::purge(&purge_error);
  bool release_locked_service=lock_query.exec("select RELEASE_LOCK('RDScheduler:TSTLOCKED')");
  if(!Expect(purge_result,"maintenance purges unlocked services while reporting contention")||
     !Expect(release_locked_service,"second connection releases locked service")||
     !Expect(!RowExists("STACK_LINES",old_duplicate_id)&&
             StackCodeCount(old_duplicate_id)==0,
             "maintenance deletes old duplicate history and its child code")||
     !Expect(!RowExists("STACK_LINES",removed_cart_id)&&
             StackCodeCount(removed_cart_id)==0,
             "maintenance deletes old history for a removed cart")||
     !Expect(RowExists("STACK_LINES",latest_cart_id)&&
             RowExists("STACK_LINES",second_latest_cart_id),
             "maintenance retains oldest latest history rows for existing carts")||
     !Expect(RowExists("STACK_LINES",first_recent_id)&&
             RowExists("STACK_LINES",middle_recent_id)&&RowExists("STACK_LINES",newest_id),
             "maintenance retains the complete recent rule window")||
     !Expect(RowExists("STACK_LINES",locked_old_duplicate_id)&&
             StackCodeCount(locked_old_duplicate_id)==1,
             "maintenance skips a service held by another connection")||
     !Expect(ServiceStackCount("TSTBATCH")==2&&
             ServiceStackCodeCount("TSTBATCH")==2,
             "maintenance deletes parents and codes across more than one batch")||
     !Expect(purge_error.contains("TSTLOCKED"),
             "maintenance reports locked-service contention")) return 1;
  RDSchedGeneration purged_restart("TSTPURGE");
  int retained_latest_sequence=0;
  for(int i=0;i<purged_restart.history().size();i++) {
    if(purged_restart.history().at(i).cart==900000) retained_latest_sequence=purged_restart.history().at(i).stack_id;
  }
  if(!Expect(purged_restart.nextStackId()==newest_stack_id+1,
             "maintenance preserves monotonic scheduler stack IDs")||
     !Expect(retained_latest_sequence==2,
             "restart retains latest per-cart history after maintenance")) return 1;

  QList<RDSchedGeneration::History> maintenance_rows;
  RDSchedGeneration::History old; old.id=1; old.cart=900000; old.stack_id=1;
  RDSchedGeneration::History latest; latest.id=2; latest.cart=900000; latest.stack_id=2;
  RDSchedGeneration::History recent; recent.id=3; recent.cart=900001; recent.stack_id=10;
  RDSchedGeneration::History purged_cart; purged_cart.id=4; purged_cart.cart=902099; purged_cart.stack_id=1;
  maintenance_rows << old << latest << recent << purged_cart;
  QSet<unsigned> existing_carts; existing_carts << 900000 << 900001;
  QSet<unsigned> retained=RDSchedHistoryRetention::retainedIds(maintenance_rows,existing_carts,2);
  if(!Expect(retained.contains(2)&&retained.contains(3)&&!retained.contains(1)&&!retained.contains(4),"retention selector keeps latest existing carts and contiguous recent history")) return 1;

  QList<RDSchedGeneration::History> song_rows;
  for(int i=1;i<=6;i++) {
    RDSchedGeneration::History row;
    row.id=100+i; row.cart=903001; row.stack_id=i;
    song_rows.prepend(row); // Retention must use sequence order, not input order.
  }
  RDSchedGeneration::History imaging_row;
  imaging_row.id=200; imaging_row.cart=902001; imaging_row.stack_id=100;
  song_rows << imaging_row;
  QSet<unsigned> song_carts; song_carts << 903001;
  QSet<unsigned> all_carts=song_carts; all_carts << 902001;
  RDSchedHistoryRetention::SeparationWindow window;
  window.carts=song_carts;
  window.length=3;
  QList<RDSchedHistoryRetention::SeparationWindow> windows;
  windows.append(window);
  retained=RDSchedHistoryRetention::retainedIds(song_rows,all_carts,2,windows);
  if(!Expect(retained.contains(104)&&retained.contains(105)&&retained.contains(106)&&
             retained.contains(200)&&!retained.contains(101)&&!retained.contains(102)&&
             !retained.contains(103),"song history retains exactly the configured duplicate window")) return 1;

  RDSchedGeneration::clearTestSeed();
  return 0;
}
