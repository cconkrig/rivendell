// Uses only a rivendell_test_* database and socketpairs, never a live PAD endpoint.
#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <rdapplication.h>
#include <rdcut.h>
#include <rddb.h>
#include <rdlogplay.h>
#include <rdtimedpadstore.h>
#include <rdrenderer.h>
#include <rddatetime.h>

static int checks=0;
static void require(bool result,const char *message)
{
  ++checks;
  if(!result) {
    fprintf(stderr,"FAIL: %s\n",message);
    exit(1);
  }
}

class RDTimedPadIntegrationTest
{
 public:
  void run();
};

void RDTimedPadIntegrationTest::run()
{
  QString error;
  const QString text="00:00:00=Bob Dylan;Like a Rolling Stone\n"
    "00:06:13=Fleetwood Mac;Dreams\n00:10:32.125=Donna Summer;I Feel Love\n";
  require(RDSqlQuery::apply("insert into `CART` (`NUMBER`,`TYPE`,`GROUP_NAME`,`TITLE`,"
    "`ARTIST`,`FORCED_LENGTH`,`AVERAGE_LENGTH`) values (12345,1,'TEST','Club Remix Show','Show Host',1200000,1200000)",&error),
    "create fixture cart");
  require(RDCut::create(12345,1),"create fixture cut");
  require(RDSqlQuery::apply("update `CUTS` set `LENGTH`=1200000,`START_POINT`=0,"
    "`END_POINT`=1200000,`VALIDITY`=2 where `CUT_NAME`='012345_001'",&error),"fixture length");
  require(RDTimedPadStore::save("012345_001",text,true,&error),"persist enabled list");
  QString loaded;
  bool enabled=false;
  require(RDTimedPadStore::load("012345_001",&loaded,&enabled,&error) && enabled && loaded==text,
          "database round trip");
  require(!RDTimedPadStore::save("012345_001","00:20:00=A;B",true,&error),
          "store rejects cue outside audio");
  require(!RDTimedPadStore::save("012345_001",QString(),true,&error),"enabled empty list rejected");
  require(RDTimedPadStore::save("012345_001",text,false,&error),"disable without deleting list");
  require(RDTimedPadStore::load("012345_001",&loaded,&enabled,&error) && !enabled && loaded==text,
          "disabled list retained");
  require(RDTimedPadStore::save("012345_001",text,true,&error),"re-enable list");
  require(!RDTimedPadStore::save("999999_999",text,true,&error),"missing cut rejected");
  require(RDCut::create(12345,2),"create copy destination cut");
  require(RDSqlQuery::apply("update `CUTS` set `LENGTH`=1200000 "
    "where `CUT_NAME`='012345_002'",&error),"copy destination length");
  require(RDTimedPadStore::copy("012345_001","012345_002",&error),
          "copy timed PAD between cuts");
  require(RDTimedPadStore::load("012345_002",&loaded,&enabled,&error) &&
          enabled && loaded==text,"copied cut retains timed PAD");
  require(RDTimedPadStore::clear("012345_002",&error),"clear cut timed PAD");
  require(RDTimedPadStore::load("012345_002",&loaded,&enabled,&error) &&
          !enabled && loaded.isEmpty(),"cleared cut uses normal PAD");
  require(RDTimedPadStore::load("012345_001",&loaded,&enabled,&error) &&
          enabled && loaded==text,"source cut retains timed PAD");

  RDEventPlayer player(rda->ripc());
  RDLogPlay log(0,&player,false,NULL);
  int fds[2];
  require(socketpair(AF_UNIX,SOCK_STREAM,0,fds)==0,"PAD capture socketpair");
  delete log.play_pad_socket[0];
  log.play_pad_socket[0]=new RDUnixSocket(&log);
  require(log.play_pad_socket[0]->setSocketDescriptor(fds[0]),"attach PAD capture socket");
  fcntl(fds[1],F_SETFL,O_NONBLOCK);
  auto readPad=[&]() {
    log.play_pad_socket[0]->flush();
    QByteArray bytes;
    char buf[8192];
    int count;
    while((count=read(fds[1],buf,sizeof(buf)))>0) {
      bytes.append(buf,count);
    }
    return bytes;
  };
  log.RDLogModel::insert(0,1);
  RDLogLine *line=log.logLine(0);
  line->setId(77);
  line->setCartNumber(12345);
  line->setCartType(RDCart::Audio);
  line->setType(RDLogLine::Cart);
  line->setCutNumber(1);
  line->setTitle("Club Remix Show");
  line->setArtist("Show Host");
  line->setForcedLength(1200000);
  line->setStatus(RDLogLine::Playing);
  line->setStartTime(RDLogLine::Initial,QTime(23,55));
  RDPlayDeck *deck=log.play_deck[0];
  deck->play_audio_point[0]=0;
  deck->play_audio_point[1]=1200000;
  deck->play_start_position=0;
  deck->play_last_start_position=0;
  deck->play_timescale_speed=int(RD_TIMESCALE_DIVISOR);
  deck->play_serial=100;
  deck->play_state=RDPlayDeck::Stopped; // Deterministic position, no hardware commands.
  line->setPlayDeck(deck);
  RDTimedPad pad;
  require(pad.parse(loaded,&error),"parse persisted list");
  log.play_timed_pad.insert(77,pad);
  log.play_timed_pad_start.insert(77,QDateTime(QDate(2026,10,25),QTime(23,55)));
  log.SendNowNext();
  QJsonObject first=QJsonDocument::fromJson(readPad()).object()["padUpdate"].toObject()["now"].toObject();
  require(first["title"]=="Like a Rolling Stone","first cue emitted");
  log.SendNowNext();
  require(readPad().isEmpty(),"unchanged cue suppressed");
  deck->play_start_position=400000;
  log.SendNowNext();
  QJsonObject second=QJsonDocument::fromJson(readPad()).object()["padUpdate"].toObject()["now"].toObject();
  require(second["title"]=="Dreams","new cue emitted within same cart");
  require(second["cartNumber"]==first["cartNumber"],"same cart identity on wire");
  require(second["length"].toInt()==259125,"song duration on wire");
  require(second["startDateTime"].toString().startsWith("2026-10-26T00:01:13"),
          "song timestamp crosses midnight correctly");
  require(second["startDateTime"].toString().endsWith("-04:00"),
          "timed song timestamp preserves an explicit timezone offset");
  require(second["startDateTime"]!=first["startDateTime"],"consumer dedup sees distinct starts");
  deck->play_start_position=1000;
  log.SendNowNext();
  require(QJsonDocument::fromJson(readPad()).object()["padUpdate"].toObject()["now"].toObject()["title"]
          =="Like a Rolling Stone","backward movement emits correct metadata");
  deck->play_start_position=400000;
  deck->play_last_start_position=400000;
  line->setStartTime(RDLogLine::Actual,QTime(0,5));
  log.play_timed_pad_start[77]=QDateTime(QDate(2026,10,26),QTime(0,5));
  log.SendNowNext();
  QJsonObject resumed=QJsonDocument::fromJson(readPad()).object()["padUpdate"].toObject()["now"].toObject();
  require(resumed["length"].toInt()==232125,"resume reports remaining audible segment");
  require(resumed["startDateTime"].toString().startsWith("2026-10-26T00:05:00"),"resume starts metadata now");
  deck->play_timescale_speed=200000;
  require(deck->padSourceToWall(10000)==5000,"source duration respects timescale");
  deck->play_state=RDPlayDeck::Playing;
  deck->play_start_position=0;
  deck->play_start_time=QTime::currentTime().addMSecs(-200000);
  require(qAbs(deck->padFilePosition()-400000)<100,"file position respects timescale");
  deck->play_state=RDPlayDeck::Stopping;
  require(qAbs(deck->padFilePosition()-400000)<100,"fading deck keeps advancing timed PAD");
  deck->play_state=RDPlayDeck::Stopped;
  deck->play_timescale_speed=int(RD_TIMESCALE_DIVISOR);
  deck->play_audio_point[0]=20000;
  deck->play_start_position=1000;
  require(deck->padFilePosition()==21000,"file position includes start marker");
  line->setStatus(RDLogLine::Finished);
  log.SendNowNext();
  require(QJsonDocument::fromJson(readPad()).object()["padUpdate"].toObject()["now"].isNull(),
          "stop removes timed now data");
  line->setStatus(RDLogLine::Playing);
  deck->play_serial=101;
  log.SendNowNext();
  require(!readPad().isEmpty(),"restart of same cart emits PAD");
  log.play_timed_pad.clear();
  log.SendNowNext();
  require(QJsonDocument::fromJson(readPad()).object()["padUpdate"].toObject()["now"].toObject()["title"]
          =="Club Remix Show","disabled timeline restores normal metadata");
  require(line->title()=="Club Remix Show","log title never overwritten");
  line->setPlayDeck(NULL);
  line->setStatus(RDLogLine::Finished);
  close(fds[1]);

  RDRenderer renderer;
  QTemporaryDir output;
  renderer.render_timed_pad=pad;
  const QString audio=output.path()+"/Club Mix.wav";
  require(renderer.WriteTimedPad(audio,&error),"renderer writes companion file");
  QFile companion(output.path()+"/Club Mix.txt");
  require(companion.open(QIODevice::ReadOnly) && companion.readAll()==text.toUtf8(),
          "companion file exactly matches import format");
  require(!renderer.WriteTimedPad(output.path()+"/missing/Show.wav",&error),"companion write failure reported");

  // Exercise the real audio renderer against the local fixture export service.
  if(getenv("RD_TEST_OUTPUT_DIR")) {
    for(int cart=12346;cart<=12347;++cart) {
      const int length=cart==12346?2000:3000;
      require(RDSqlQuery::apply(QString("insert into `CART` (`NUMBER`,`TYPE`,`GROUP_NAME`,"
        "`TITLE`,`ARTIST`,`FORCED_LENGTH`,`CUT_QUANTITY`) values (%1,1,'TEST','Track %1',"
        "'Artist %1',%2,1)").arg(cart).arg(length),&error),"create render source cart");
      require(RDCut::create(cart,1),"create render source cut");
      require(RDSqlQuery::apply(QString("update `CUTS` set `LENGTH`=%1,`END_POINT`=%1,"
        "`START_POINT`=0,`SEGUE_START_POINT`=%2,`SEGUE_END_POINT`=%1,`SEGUE_GAIN`=-3000,"
        "`VALIDITY`=2 where `CART_NUMBER`=%3").arg(length).arg(cart==12346?1500:-1).arg(cart),
        &error),"set fixture render markers");
    }
    require(RDTimedPadStore::save("012346_001","00:00:00=First;Opening\n"
      "00:00:01=Second;Nested Song\n",true,&error),"source cut nested PAD");
    RDLogModel model;
    model.insert(0,2);
    for(int i=0;i<2;++i) {
      RDLogLine *ll=model.logLine(i);
      ll->setType(RDLogLine::Cart);
      ll->setCartType(RDCart::Audio);
      ll->setCartNumber(12346+i);
      ll->setTransType(i==0?RDLogLine::Play:RDLogLine::Segue);
      ll->setTitle(QString("Track %1").arg(12346+i));
      ll->setArtist(QString("Artist %1").arg(12346+i));
    }
    RDSettings settings;
    settings.setFormat(RDSettings::Pcm16);
    settings.setChannels(1);
    settings.setSampleRate(rda->system()->sampleRate());
    settings.setNormalizationLevel(0);
    RDRenderer audioRenderer;
    audioRenderer.setTimedPadEnabled(true);
    const QString renderFile=QString::fromLocal8Bit(getenv("RD_TEST_OUTPUT_DIR"))+"/rendered.wav";
    error.clear();
    const bool ok=audioRenderer.renderToFile(renderFile,&model,&settings,QTime(12,0),true,&error,0,1);
    if(!ok) {
      fprintf(stderr,"Audio render error: %s\n",error.toUtf8().constData());
    }
    require(ok,"actual PCM log render succeeds");
    require(audioRenderer.timedPadText()=="00:00:00=First;Opening\n"
      "00:00:01=Second;Nested Song\n00:00:01.500=Artist 12347;Track 12347\n",
      "real renderer companion follows segue and nested cues");
    require(audioRenderer.warnings().isEmpty(),"render has no missing audio/PAD warnings");
  }
  printf("timed_pad_integration_test: %d checks passed\n",checks);
}

int main(int argc,char **argv)
{
  QApplication app(argc,argv);
  const char *database=getenv("RD_TEST_DATABASE");
  RDConfig config;
  config.load();
  if(!database || !QString::fromUtf8(database).startsWith("rivendell_test_") ||
     config.mysqlDbname()!=QString::fromUtf8(database)) {
    return 77;
  }
  QString error;
  rda=new RDApplication("Timed PAD Test","timed_pad_integration_test","",false,NULL);
  if(!rda->open(&error,NULL,false,false)) {
    fprintf(stderr,"%s\n",error.toUtf8().constData());
    return 1;
  }
  RDTimedPadIntegrationTest test;
  rda->user()->setName("user");
  test.run();
  return 0;
}
