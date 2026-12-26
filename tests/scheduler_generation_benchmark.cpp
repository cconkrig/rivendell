// Benchmark the actual clock/event generator against a disposable database.
// Licensed under the GNU General Public License, version 2.

#include <cstdio>
#include <cstdlib>

#include <QApplication>
#include <QDate>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "rdapplication.h"
#include "rdclock.h"
#include "rdconfig.h"
#ifdef RD_BENCHMARK_GENERATION_CONTEXT
#include "rdschedgeneration.h"
#endif

static void require(bool success,const QString &message)
{
  if(!success) {
    fprintf(stderr,"%s\n",message.toUtf8().constData());
    exit(1);
  }
}

static qlonglong questions()
{
  QSqlQuery query("show session status like 'Questions'");
  require(query.next(),query.lastError().text());
  return query.value(1).toLongLong();
}

int main(int argc,char **argv)
{
  const QString database=qEnvironmentVariable("RD_BENCHMARK_DATABASE");
  const QString service=qEnvironmentVariable("RD_BENCHMARK_SERVICE");
  const QDate date=QDate::fromString(qEnvironmentVariable("RD_BENCHMARK_DATE"),
                                   Qt::ISODate);
  require(database.startsWith("rivendell_test_")&&!service.isEmpty()&&date.isValid(),
          "Set RD_BENCHMARK_DATABASE=rivendell_test_..., RD_BENCHMARK_SERVICE, "
          "and RD_BENCHMARK_DATE=YYYY-MM-DD. Use only a disposable restored copy.");
  RDConfig config;
  config.load();
  require(config.mysqlDbname().startsWith("rivendell_test_"),
          "rd.conf must also select a disposable rivendell_test_ database.");
  QApplication app(argc,argv);

  // Use the application's normal configuration/accessors, without contacting
  // RIPC/CAE or starting station services. The harness never upgrades a schema.
  rda=static_cast<RDApplication *>(new RDCoreApplication(
        "SchedulerBenchmark","scheduler_generation_benchmark","",false,NULL));
  QString error;
  require(rda->open(&error,NULL,false,false),error);
  QSqlDatabase db=QSqlDatabase::database();
  db.close();
  db.setDatabaseName(database);
  db.setConnectOptions("UNIX_SOCKET="+qEnvironmentVariable("MYSQL_UNIX_PORT"));
  require(db.open(),db.lastError().text());
  QSqlQuery exists;
  exists.prepare("select count(*) from LOG_LINES where LOG_NAME=?");
  exists.addBindValue("scheduler_benchmark");
  require(exists.exec()&&exists.next(),exists.lastError().text());
  require(exists.value(0).toInt()==0,
          "Restore a fresh fixture before each run; benchmark log already exists.");

  QString report;
  const qlonglong initial_questions=questions();
  QElapsedTimer timer;
  timer.start();
#ifdef RD_BENCHMARK_GENERATION_CONTEXT
  // Matched timing runs use the default seed; multi-night fixture runs can
  // model a fresh process seed each night without adding a production option.
  bool seed_ok=false;
  unsigned seed=qEnvironmentVariable("RD_BENCHMARK_SEED").toUInt(&seed_ok);
  RDSchedGeneration::setTestSeed(seed_ok ? seed : 8675309);
  RDSchedulerServiceLock lock(service,&error);
  require(lock.isLocked(),error);
  RDSchedGeneration generation(service,&lock);
  require(generation.isReady(&error),error);
#else
  srand(8675309);
#endif
  for(int hour=0;hour<24;hour++) {
    QSqlQuery query;
    query.prepare("select CLOCK_NAME from SERVICE_CLOCKS "
                  "where SERVICE_NAME=? and HOUR=?");
    query.addBindValue(service);
    query.addBindValue(24*(date.dayOfWeek()-1)+hour);
    require(query.exec(),query.lastError().text());
    if(!query.next()||query.value(0).toString().isEmpty()) {
      continue;
    }
    RDClock clock(rda->station());
    clock.setClockName(query.value(0).toString());
    require(clock.load(),"Cannot load configured clock");
#ifdef RD_BENCHMARK_GENERATION_CONTEXT
    require(clock.generateLog(hour,"scheduler_benchmark",service,&report,
                              &generation,date),report);
#else
    require(clock.generateLog(hour,"scheduler_benchmark",service,&report),report);
#endif
  }
  const qint64 elapsed=timer.elapsed();
  const qlonglong query_count=questions()-initial_questions;
  QSqlQuery totals("select count(*),count(distinct l.CART_NUMBER) "
                   "from LOG_LINES l join CART c on c.NUMBER=l.CART_NUMBER "
                   "where l.LOG_NAME='scheduler_benchmark' and c.GROUP_NAME='MUSIC'");
  require(totals.next(),totals.lastError().text());
  QJsonObject result;
  result.insert("elapsed_ms",elapsed);
  result.insert("queries",query_count);
  result.insert("music_selections",totals.value(0).toInt());
  result.insert("distinct_music_carts",totals.value(1).toInt());
  result.insert("rule_warnings",report.count("Rule broken:"));
  result.insert("rotation_reuses",report.count("Rotation reuse:"));
  if(!report.isEmpty()) fprintf(stderr,"%s",report.toUtf8().constData());
  printf("%s\n",QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
  return 0;
}
