// log_update_test.cpp
// Run only in the disposable database made by run_play_deck_position.py.

#include <QApplication>
#include <QFile>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>

#include <rdapplication.h>
#include <rdcart.h>
#include <rddb.h>
#include <rdwavefile.h>

#include "../rdairplay/list_logs.h"
#include "log_update_test.h"

bool LogUpdateTest::CheckSelector()
{
  RDEventPlayer player(rda->ripc());
  RDLogPlay play(0,&player,false,NULL);
  ListLogs dialog(&play,NULL);
  RDTableView *view=dialog.findChild<RDTableView *>();
  RDLogListModel *model=dialog.findChild<RDLogListModel *>();
  QString name="position-fixture";
  QString service="TEST";
  RDLogLock *lock=NULL;
  int rows=0;
  bool passed=false;

  if((view==NULL)||(model==NULL)) {
    return false;
  }
  QTimer::singleShot(0,&dialog,[&]() {
    rows=model->rowCount();
    view->selectRow(rows-1);
    view->scrollToBottom();
    passed=view->selectionModel()->hasSelection()&&
      (view->verticalScrollBar()->value()>0);
    dialog.reject();
  });
  dialog.exec(&name,&service,&lock);
  if(!passed||!RDSqlQuery::apply(
     "update LOGS set LOG_EXISTS='N' where NAME='selector-01'")) {
    return false;
  }

  QTimer::singleShot(0,&dialog,[&]() {
    passed=(model->rowCount()==rows-1)&&
      !view->selectionModel()->hasSelection()&&
      (view->verticalScrollBar()->value()==0);
    if(!qgetenv("RD_TEST_SCREENSHOT").isEmpty()) {
      passed=dialog.grab().save("select-log.png")&&passed;
    }
    dialog.reject();
  });
  dialog.exec(&name,&service,&lock);
  return passed;
}


bool LogUpdateTest::CheckSegues()
{
  RDCart cart(810012);
  for(int i=0;i<2;i++) {
    if(i&&!RDSqlQuery::apply("update CUTS set EVERGREEN='Y' "
                             "where CART_NUMBER=810012")) {
      return false;
    }
    cart.updateLength();
    if((cart.averageSegueLength()!=5000)||(cart.averageHookLength()!=3000)) {
      return false;
    }
  }
  RDLogModel log;
  log.setLogName("segue-fixture");
  if(log.load()!=2) {
    return false;
  }
  RDLogLine *first=log.logLine(0);
  RDLogLine *second=log.logLine(1);
  first->setTimeType(RDLogLine::Hard);
  first->setStartTime(RDLogLine::Logged,QTime(10,0,0));
  second->setTransType(RDLogLine::Segue);
  if(log.blockStartTime(1)!=QTime(10,2,55)) {
    return false;
  }
  second->setTimeType(RDLogLine::Hard);
  second->setStartTime(RDLogLine::Logged,QTime(10,3,0));
  int nominal=0;
  int actual=0;
  if(!log.blockLength(&nominal,&actual,0)||(actual!=175000)) {
    return false;
  }
  second->setTimeType(RDLogLine::Relative);
  first->setStartPoint(1500,RDLogLine::LogPointer);
  first->setSegueStartPoint(170750,RDLogLine::LogPointer);
  return log.blockStartTime(1)==QTime(10,2,49,250);
}


bool LogUpdateTest::CheckWave(const QString &title)
{
  QTemporaryDir dir;
  if(!dir.isValid()) {
    return false;
  }
  QString path=dir.filePath("metadata.wav");
  RDWaveFile wave(path);
  wave.setFormatTag(WAVE_FORMAT_PCM);
  wave.setChannels(1);
  wave.setSamplesPerSec(48000);
  wave.setBitsPerSample(16);
  QString xml="<title>"+title+"</title>";
  wave.setRdxlContents(xml);
  short samples[4800]={0};
  if(!wave.createWave()||
     (wave.writeWave(samples,sizeof(samples))<=0)) {
    return false;
  }
  wave.closeWave();

  QFile file(path);
  if(!file.open(QIODevice::ReadOnly)) {
    return false;
  }
  QByteArray data=file.readAll();
  int pos=data.indexOf("rdxl");
  if((pos<12)||(pos+8>data.size())) {
    return false;
  }
  unsigned size=qFromLittleEndian<quint32>(data.constData()+pos+4);
  if((size%2)||(size>unsigned(data.size()-pos-8))||
     (data.mid(pos+8,size).trimmed()!=xml.toUtf8())) {
    return false;
  }
  int audio=data.indexOf("data",pos+8+size);
  RDWaveFile check(path);
  return (audio>0)&&(audio%2==0)&&check.openWave()&&
    (check.getSampleLength()==4800);
}


int LogUpdateTest::run()
{
  if(!CheckSelector()) {
    fprintf(stderr,"Reopening Select Log retained stale data or state\n");
    return 1;
  }
  if(!CheckSegues()) {
    fprintf(stderr,"Incorrect segue estimate or multi-cut average\n");
    return 1;
  }
  if(!CheckWave("Cafe")||!CheckWave(QString::fromUtf8("Caf\xc3\xa9"))) {
    fprintf(stderr,"RDXL byte count or audio alignment is incorrect\n");
    return 1;
  }
  return 0;
}


int main(int argc,char *argv[])
{
  if(qgetenv("RD_TEST_DATABASE")!="rivendell_test_position") {
    return 77;
  }
  QApplication app(argc,argv,false);
  RDConfig config;
  config.load();
  if((config.mysqlDbname()!="rivendell_test_position")||
     (config.stationName()!="position-lab")) {
    return 77;
  }
  QString error;
  rda=new RDApplication("log_update_test","log_update_test","",false,NULL);
  if(!rda->open(&error,NULL,false,false)) {
    fprintf(stderr,"%s\n",qPrintable(error));
    return 1;
  }
  rda->user()->setName("user");
  LogUpdateTest test;
  return test.run();
}
