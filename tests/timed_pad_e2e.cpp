// Real CAE/RIPC/PAD/rdxport test. No private playback state or socket substitutes.
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QThread>
#include <functional>
#include <time.h>
#include <rdapplication.h>
#include <rdaudioimport.h>
#include <rdcae.h>
#include <rdlogplay.h>
#include <rdrenderer.h>
#include <rdtimedpadstore.h>
#include <rdtimedpaddialog.h>

static QFile actions;
static QJsonObject latest;
static int checks=0;
static double monotonic()
{
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC,&ts);
  return ts.tv_sec+ts.tv_nsec/1e9;
}
static void event(const QString &name,QJsonObject fields=QJsonObject())
{
  fields.insert("event",name);
  fields.insert("monotonic",monotonic());
  fields.insert("time",QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
  actions.write(QJsonDocument(fields).toJson(QJsonDocument::Compact)+"\n");
  actions.flush();
  fprintf(stdout,"%s\n",name.toUtf8().constData());
  fflush(stdout);
}
static void require(bool ok,const QString &message)
{
  ++checks;
  if(!ok) {
    event("FAIL",QJsonObject{{"message",message}});
    fprintf(stderr,"%s\n",message.toUtf8().constData());
    exit(1);
  }
}
static bool until(const std::function<bool()> &predicate,int timeout=10000)
{
  QElapsedTimer timer;
  timer.start();
  do {
    qApp->processEvents(QEventLoop::AllEvents,20);
    if(predicate()) {
      return true;
    }
    QThread::msleep(10);
  } while(timer.elapsed()<timeout);
  return false;
}
static void pump(int msecs)
{
  until([](){return false;},msecs);
}
static QString nowTitle()
{
  return latest.value("now").toObject().value("title").toString();
}
static bool title(const QString &value)
{
  return nowTitle()==value;
}

static void importAudio(unsigned cart,const QString &filename)
{
  RDSettings settings;
  settings.setFormat(RDSettings::Pcm16);
  settings.setChannels(1);
  settings.setSampleRate(48000);
  settings.setNormalizationLevel(0);
  RDAudioImport importer;
  importer.setCartNumber(cart);
  importer.setCutNumber(1);
  importer.setSourceFile(filename);
  importer.setDestinationSettings(&settings);
  importer.setUseMetadata(false);
  RDAudioConvert::ErrorCode conversion;
  const RDAudioImport::ErrorCode result=importer.runImport("user",QString(),&conversion);
  require(result==RDAudioImport::ErrorOk,
    "Real audio import: "+RDAudioImport::errorText(result,conversion));
  RDCut cut(cart,1);
  require(cut.length()==5400000,"Imported audio must be exactly 90 minutes");
  event("import_complete",QJsonObject{{"cart",int(cart)},{"length",int(cut.length())}});
}

static void cases(unsigned cart,const QString &stage)
{
  RDEventPlayer player(rda->ripc());
  auto makeLog=[&]() {
    RDLogPlay *log=new RDLogPlay(0,&player,false,NULL);
    int cards[2]={0,0};
    int ports[2]={0,0};
    QString labels[2],rml[2];
    log->setChannels(cards,ports,labels,rml,rml);
    log->setDefaultServiceName("Production");
    log->setOpMode(RDAirPlayConf::Manual);
    log->insert(0,cart,RDLogLine::Play);
    require(log->logLine(0)!=NULL && log->logLine(0)->state()==RDLogLine::Ok,
            "Real log load selected an available audio cut");
    return log;
  };
  auto start=[&](RDLogPlay *log,int offset,const QString &expected,const QString &scenario) {
    log->logLine(0)->setPlayPosition(offset);
    event("play_request",QJsonObject{{"stage",stage},{"scenario",scenario},
      {"cart",int(cart)},{"offset",offset},{"expected",expected}});
    require(log->play(0,RDLogLine::StartManual),"Playback request accepted");
    require(until([&](){return log->status(0)==RDLogLine::Playing && title(expected) &&
      latest.value("now").toObject().value("cartNumber").toInt()==int(cart);}),
      "Actual PAD at playback start: "+expected+" (received "+nowTitle()+")");
    event("playing",QJsonObject{{"stage",stage},{"scenario",scenario},
      {"cart",int(cart)},{"offset",offset},{"expected",expected}});
  };
  auto stop=[&](RDLogPlay *log) {
    event("stop_request",QJsonObject{{"stage",stage}});
    require(log->stop(),"Stop request accepted");
    require(until([&](){return log->status(0)==RDLogLine::Finished;}),"CAE stop acknowledged");
    require(until([](){return latest.value("now").isNull();}),"Stopped PAD clears now");
    pump(500);
    delete log;
  };

  RDLogPlay *log=makeLog();
  start(log,0,"Opening - 330 Hz","pause_resume");
  pump(2500);
  event("pause_request",QJsonObject{{"stage",stage}});
  require(log->pause(0),"Pause request accepted");
  require(until([&](){return log->status(0)==RDLogLine::Paused;}),"CAE pause acknowledged");
  const unsigned paused=log->logLine(0)->playPosition();
  event("paused",QJsonObject{{"stage",stage},{"position",int(paused)}});
  pump(7000); // Cross the first cue's wall time while source audio is paused.
  require(log->logLine(0)->playPosition()==paused,"Paused playback position remains fixed");
  require(!title("Track 02 - 440 Hz"),"No future song PAD while paused");
  event("resume_request",QJsonObject{{"stage",stage},{"position",int(paused)}});
  require(log->play(0,RDLogLine::StartManual),"Resume request accepted");
  require(until([&](){return log->status(0)==RDLogLine::Playing && title("Opening - 330 Hz");}),
          "Resume emits the correct current song");
  event("resumed",QJsonObject{{"stage",stage}});
  require(until([](){return title("Track 02 - 440 Hz");},8000),"Next cue emitted after resumed source reaches it");
  event("cue_after_resume",QJsonObject{{"stage",stage},{"position",int(log->logLine(0)->playPosition())}});
  pump(1500);
  stop(log);

  log=makeLog();
  start(log,2704000,"Midpoint A - 660 Hz","midpoint");
  require(until([](){return title("Midpoint B - 770 Hz");},7000),"Cue transition at 45:08");
  event("midpoint_cue",QJsonObject{{"stage",stage}});
  pump(1500);
  stop(log);

  log=makeLog();
  start(log,5395000,"Closing A - 880 Hz","near_end");
  require(until([](){return title("Closing B - 990 Hz");},6000),"Cue transition at 89:58");
  event("closing_cue",QJsonObject{{"stage",stage}});
  require(until([&](){return log->status(0)==RDLogLine::Finished;},5000),"Natural end at 90 minutes");
  require(until([](){return latest.value("now").isNull();}),"Natural end clears actual PAD");
  event("natural_end",QJsonObject{{"stage",stage}});
  pump(700);
  delete log;
}

int main(int argc,char **argv)
{
  QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc,argv);
  const QString work=QString::fromLocal8Bit(qgetenv("RD_E2E_WORK"));
  const QString database=QString::fromLocal8Bit(qgetenv("RD_TEST_DATABASE"));
  RDConfig config;
  config.load();
  if(qgetenv("RD_E2E_NETWORK_ISOLATED")!="yes" || work.isEmpty() ||
     !database.startsWith("rivendell_test_timed_pad_e2e_") || config.mysqlDbname()!=database) {
    return 77;
  }
  actions.setFileName(work+"/actions.jsonl");
  if(!actions.open(QIODevice::WriteOnly)) {
    return 1;
  }
  QString error;
  rda=new RDApplication("Timed PAD E2E","timed_pad_e2e","",false,NULL);
  require(rda->open(&error,NULL,false,false),"Open isolated Rivendell context: "+error);
  rda->user()->setName("user");
  bool ripc=false,cae=false;
  QObject::connect(rda->ripc(),&RDRipc::connected,[&](bool value){ripc=value;});
  QObject::connect(rda->cae(),&RDCae::isConnected,[&](bool value){cae=value;});
  rda->ripc()->connectHost("127.0.0.1",RIPCD_TCP_PORT,rda->config()->password());
  require(until([&](){return ripc;}),"Real RIPC connected");
  require(rda->cae()->connectHost(&error),"Real CAE connection requested: "+error);
  require(until([&](){return cae;}),"Real CAE authenticated");
  QFile positions(work+"/cae-position.jsonl");
  require(positions.open(QIODevice::WriteOnly),"Open native CAE position capture");
  QObject::connect(rda->cae(),&RDCae::playPositionChanged,[&](unsigned serial,unsigned position) {
    QJsonObject point{{"monotonic",monotonic()},{"serial",int(serial)},{"position",int(position)}};
    positions.write(QJsonDocument(point).toJson(QJsonDocument::Compact)+"\n");
    positions.flush();
  });
  QTcpSocket padSocket;
  QFile padFile(work+"/client-pad.jsonl");
  require(padFile.open(QIODevice::WriteOnly),"Open client PAD capture");
  QByteArray document;
  int depth=0;
  bool inString=false,escaped=false;
  QObject::connect(&padSocket,&QTcpSocket::readyRead,[&]() {
    const QByteArray bytes=padSocket.readAll();
    for(char ch:bytes) {
      if(depth==0 && ch!='{') continue;
      document+=ch;
      if(inString) {
        if(escaped) escaped=false;
        else if(ch=='\\') escaped=true;
        else if(ch=='"') inString=false;
      }
      else if(ch=='"') inString=true;
      else if(ch=='{') ++depth;
      else if(ch=='}') --depth;
      if(depth==0) {
        const QJsonObject parsed=QJsonDocument::fromJson(document).object();
        require(parsed.contains("padUpdate"),"Valid JSON from real PAD TCP stream");
        latest=parsed.value("padUpdate").toObject();
        QJsonObject received{{"monotonic",monotonic()},{"document",parsed}};
        padFile.write(QJsonDocument(received).toJson(QJsonDocument::Compact)+"\n");
        padFile.flush();
        document.clear();
      }
    }
  });
  padSocket.connectToHost("127.0.0.1",34289);
  require(padSocket.waitForConnected(5000),"Real TCP PAD connection established");
  event("services_ready");

  importAudio(810001,work+"/original-show.wav");
  QFile input(work+"/original-show.txt");
  require(input.open(QIODevice::ReadOnly),"Read generated timed text file");
  const QString timedText=QString::fromUtf8(input.readAll());
  require(RDTimedPadStore::save("810001_001",timedText,true,&error),"Attach original timed text: "+error);
  cases(810001,"original");

  RDLogModel model;
  model.insert(0,1);
  model.logLine(0)->loadCart(810001,RDLogLine::Play,0,false);
  model.logLine(0)->setTransType(RDLogLine::Play);
  RDSettings settings;
  settings.setFormat(RDSettings::Pcm16);
  settings.setChannels(1);
  settings.setSampleRate(48000);
  settings.setNormalizationLevel(0);
  RDRenderer renderer;
  renderer.setTimedPadEnabled(true);
  event("render_start");
  require(renderer.renderToFile(work+"/rendered-show.wav",&model,&settings,
    QTime(12,0),true,&error,0,0),"Real 90-minute rendering: "+error);
  require(renderer.warnings().isEmpty(),"No audio/PAD render warnings");
  QFile renderedText(work+"/rendered-show.txt");
  require(renderedText.open(QIODevice::ReadOnly),"Companion text file exists");
  const QString reimportedText=QString::fromUtf8(renderedText.readAll());
  require(reimportedText==timedText,"Full rendered timed text matches original timeline");
  event("render_complete");
  importAudio(810002,work+"/rendered-show.wav");
  RDTimedPadDialog dialog("810002_001",QString(),false,5400000);
  QTimer chooserPoll;
  int chooserAttempts=0;
  QObject::connect(&chooserPoll,&QTimer::timeout,[&]() {
    require(++chooserAttempts<=20,"Actual file chooser completed within five seconds");
    QFileDialog *chooser=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    if(!chooser) return;
    QLineEdit *filename=chooser->findChild<QLineEdit *>("fileNameEdit");
    QDialogButtonBox *buttons=chooser->findChild<QDialogButtonBox *>();
    require(filename!=NULL && buttons!=NULL,"Actual timed PAD file chooser opened");
    filename->setText(work+"/rendered-show.txt");
    buttons->button(QDialogButtonBox::Open)->click();
  });
  chooserPoll.start(250);
  require(QMetaObject::invokeMethod(&dialog,"loadFile",Qt::DirectConnection),"Use actual Load Text File action");
  chooserPoll.stop();
  require(dialog.padText()==reimportedText,"Editor loaded the rendered text file exactly");
  dialog.findChild<QCheckBox *>()->setChecked(true);
  require(dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->isEnabled(),
          "Reimported timed list passes editor validation");
  dialog.show();
  pump(100);
  require(dialog.grab().save(work+"/reimport-timed-pad.png"),"Capture actual reimported timed PAD screen");
  dialog.hide();
  require(RDTimedPadStore::save("810002_001",dialog.padText(),dialog.padEnabled(),&error),
          "Save the text loaded through the actual editor");
  event("roundtrip_text_loaded");
  cases(810002,"roundtrip");
  event("PASS",QJsonObject{{"checks",checks},{"fixture_duration_ms",5400000}});
  return 0;
}
