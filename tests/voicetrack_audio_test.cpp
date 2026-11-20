// Real CAE/JACK regression driver. Run through run_voicetrack_audio_test.py.
// GNU General Public License, version 2.
#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTcpServer>
#include <QTimer>
#include <cstdio>
#include <cstdlib>

#include <rdapplication.h>
#include <rd.h>
#include <rdconfig.h>
#include <rdlog.h>
#include <rdlogplay.h>
#include <rdtrackerwidget.h>
#include <rduser.h>

static void require(bool value,const QString &message)
{
  if(!value) {
    fprintf(stderr,"voicetrack_audio_test: %s\n",message.toUtf8().constData());
    exit(1);
  }
}


class RDVoiceTrackAudioTest
{
 public:
  int run(const QString &mode,int voice_end,int voice_segue_end);
};


static void WriteReadyFile(const QString &filename,const RDLogLine &voice,
                           const RDCut &cut)
{
  require(!filename.isEmpty(),"recording test requires RD_AUDIO_TEST_READY_FILE");
  QJsonObject result;
  result["cart_number"]=QString::number(voice.cartNumber());
  result["cut_name"]=voice.cutName();
  result["cut_length_ms"]=(int)cut.length();
  result["cut_end_ms"]=cut.endPoint();
  result["log_start_ms"]=voice.startPoint();
  result["log_end_ms"]=voice.endPoint();
  result["log_segue_start_ms"]=voice.segueStartPoint();
  result["log_segue_end_ms"]=voice.segueEndPoint();
  result["log_fadedown_ms"]=voice.fadedownPoint();

  QSaveFile file(filename);
  require(file.open(QIODevice::WriteOnly),
          "open recording-ready result");
  const QByteArray data=QJsonDocument(result).toJson(QJsonDocument::Compact);
  require(file.write(data)==data.size(),
          "write recording-ready result");
  require(file.commit(),"commit recording-ready result");
}

int RDVoiceTrackAudioTest::run(const QString &mode,int voice_end,int voice_segue_end)
{
  const bool recording=(mode=="record-tracker")||(mode=="record-airplay");
  const bool tracker=(mode=="tracker")||(mode=="record-tracker");
  const bool overlap=(mode=="airplay-overlap");
  const int playback_ms=qMax(8000,qEnvironmentVariableIntValue("RD_AUDIO_TEST_PLAYBACK_MS"));
  RDLogLine previous,voice,music;
  if(!recording) {
    voice.loadCart(999997,RDLogLine::Segue,0,false);
    require(voice.state()==RDLogLine::Ok,"load fixture voice");
    voice.setId(1);
    voice.setStatus(RDLogLine::Scheduled);
    voice.setSource(RDLogLine::Tracker);
    voice.setTransType(RDLogLine::Play);
    voice.setStartPoint(0,RDLogLine::LogPointer);
    voice.setEndPoint(voice_end,RDLogLine::LogPointer);
    voice.setSegueStartPoint(500,RDLogLine::LogPointer);
    voice.setSegueEndPoint(voice_segue_end,RDLogLine::LogPointer);
    voice.setSegueGain(0);
    voice.setFadeupPoint(0,RDLogLine::LogPointer);
    voice.setFadedownPoint(voice_end,RDLogLine::LogPointer);
    voice.setDuckUpGain(0);
    voice.setDuckDownGain(0);
  }
  music.loadCart(999998,RDLogLine::Play,0,false);
  require(music.state()==RDLogLine::Ok,"load fixture music");
  music.setId(2);
  music.setStatus(RDLogLine::Scheduled);
  music.setTransType(RDLogLine::Segue);
  music.setTalkStartPoint(0);
  bool music_post_set=false;
  const int music_post=qEnvironmentVariableIntValue("RD_AUDIO_TEST_MUSIC_POST",
                                                     &music_post_set);
  music.setTalkEndPoint(music_post_set ? music_post : 2000);
  music.setDuckUpGain(0);
  music.setDuckDownGain(0);

  // Use the same model persistence as Save/Next, then play the reloaded lines.
  const QString logname=QString("voice_audio_%1_%2").arg(mode).arg(voice_end);
  QString error;
  require(!RDLog::exists(logname),"audio fixture log must be new");
  require(RDLog::create(logname,"FGR",QDate::currentDate(),"",&error,rda->config()),error);
  RDLogModel saved(logname,false);
  const int voice_line=overlap ? 1 : (recording ? 1 : 0);
  saved.insert(0,recording ? 4 : voice_line+2);
  if(overlap||recording) {
    previous.loadCart(999996,RDLogLine::Segue,0,false);
    require(previous.state()==RDLogLine::Ok,"load preceding audio fixture");
    previous.setId(0);
    previous.setStatus(RDLogLine::Scheduled);
    previous.setTransType(RDLogLine::Play);
    previous.setSegueStartPoint(500,RDLogLine::LogPointer);
    previous.setSegueEndPoint(3000,RDLogLine::LogPointer);
    previous.setSegueGain(0);
    *saved.logLine(0)=previous;
    if(!recording) {
      voice.setTransType(RDLogLine::Segue);
    }
  }
  if(recording) {
    RDLogLine track;
    track.setId(1);
    track.setStatus(RDLogLine::Scheduled);
    track.setType(RDLogLine::Track);
    track.setTransType(RDLogLine::Segue);
    track.setMarkerComment("Synthetic voice post regression");
    *saved.logLine(voice_line)=track;
    RDLogLine next_track;
    next_track.setId(3);
    next_track.setStatus(RDLogLine::Scheduled);
    next_track.setType(RDLogLine::Track);
    next_track.setTransType(RDLogLine::Stop);
    next_track.setMarkerComment("Synthetic following track");
    *saved.logLine(voice_line+2)=next_track;
  }
  else {
    *saved.logLine(voice_line)=voice;
  }
  *saved.logLine(voice_line+1)=music;
  saved.save(rda->config(),false);
  saved.saveModified(rda->config(),false);
  RDLogModel reloaded(logname,false);
  require(reloaded.load(true)==(recording ? 4 : voice_line+2),
          "reload saved voice and music");
  voice=*reloaded.logLine(voice_line);
  music=*reloaded.logLine(voice_line+1);
  if(!recording) {
    // The tracker calls setEvent in GetCutName before preparing its decks.
    require(voice.setEvent(0,music.transType(),false)==RDLogLine::Ok&&
            music.setEvent(0,RDLogLine::Stop,false)==RDLogLine::Ok,
            "select cuts for reloaded fixture lines");
    require(voice.endPoint()==voice_end&&voice.segueEndPoint()==voice_segue_end&&
            voice.fadedownPoint()==voice_end&&voice.segueStartPoint()==500,
            "save/reload altered voice endpoint or transition markers");
  }

  QEventLoop loop;
  if(recording) {
    QString import_path;
    RDTrackerWidget widget(&import_path);
    widget.resize(widget.sizeHint());
    widget.show();
    QCoreApplication::processEvents();
    require(widget.load(logname),"load recording fixture in tracker");
    require(widget.d_track_line==voice_line&&
            widget.d_loglines[1]->type()==RDLogLine::Track,
            "tracker did not select recording placeholder");

    QTimer record_wait;
    record_wait.setInterval(10);
    QTimer record_start_timer;
    record_start_timer.setSingleShot(true);
    record_start_timer.setTimerType(Qt::PreciseTimer);
    QTimer track2_timer;
    track2_timer.setSingleShot(true);
    track2_timer.setTimerType(Qt::PreciseTimer);
    QTimer record_stop_timer;
    record_stop_timer.setSingleShot(true);
    record_stop_timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&record_start_timer,&QTimer::timeout,&widget,[&widget,&record_wait]() {
      widget.recordData();
      record_wait.start();
    });
    QObject::connect(&track2_timer,&QTimer::timeout,&widget,[&widget]() {
      widget.track2Data();
    });
    QObject::connect(&record_stop_timer,&QTimer::timeout,&widget,[&widget]() {
      widget.finishedData();
    });
    QObject::connect(&record_wait,&QTimer::timeout,&widget,[&]() {
      if(!widget.d_recording) {
        return;
      }
      record_wait.stop();
      track2_timer.start(500);
      record_stop_timer.start(voice_end);
    });

    QTimer previous_wait;
    previous_wait.setInterval(10);
    QObject::connect(&previous_wait,&QTimer::timeout,&widget,[&]() {
      if(widget.d_deck[0]->state()!=RDPlayDeck::Playing) {
        return;
      }
      previous_wait.stop();
      record_start_timer.start(250);
    });
    widget.track1Data();
    previous_wait.start();

    QTimer save_wait;
    save_wait.setInterval(10);
    QObject::connect(&save_wait,&QTimer::timeout,&widget,[&]() {
      if(widget.d_recording||widget.d_loglines[1]->type()!=RDLogLine::Cart||
         widget.d_loglines[1]->source()!=RDLogLine::Tracker) {
        return;
      }
      save_wait.stop();
      const int drag_pixels=qEnvironmentVariableIntValue("RD_AUDIO_TEST_DRAG_PIXELS");
      if(drag_pixels!=0) {
        widget.DragTrack(2,drag_pixels);
        widget.finishedData();
      }
      RDLogModel persisted(logname,false);
      require(persisted.load(true)==4,"reload recorded log");
      voice=*persisted.logLine(voice_line);
      RDLogLine next=*persisted.logLine(voice_line+1);
      require(voice.setEvent(0,next.transType(),false)==RDLogLine::Ok,
              "select cut for reloaded recorded voice");
      require(voice.type()==RDLogLine::Cart&&voice.source()==RDLogLine::Tracker&&
              !voice.cutName().isEmpty(),"Save did not persist recorded voice");
      RDCut cut(voice.cutName());
      // Dummy JACK's sample clock need not match the wall-clock stop timer.
      // The runner compares raw sample count, saved endpoints and playout.
      require(qAbs(cut.endPoint()-voice_end)<=qMax(250,voice_end/10)&&
              voice.endPoint()==cut.endPoint()&&
              voice.segueEndPoint()==voice.endPoint()&&
              voice.fadedownPoint()==cut.endPoint(),
              QString("record Save endpoint mismatch: requested %1 ms, cut %2 ms, log %3/%4/%5 ms")
              .arg(voice_end).arg(cut.endPoint()).arg(voice.endPoint())
              .arg(voice.segueEndPoint()).arg(voice.fadedownPoint()));
      WriteReadyFile(qEnvironmentVariable("RD_AUDIO_TEST_READY_FILE"),voice,cut);
      widget.nextData();
      require(widget.d_track_line==voice_line+2&&
              widget.d_loglines[1]->type()==RDLogLine::Track,
              "Save/Next did not select the following track");

      QTimer *go_wait=new QTimer(&widget);
      go_wait->setInterval(10);
      QObject::connect(go_wait,&QTimer::timeout,&widget,[&,go_wait]() {
        if(!QFile::exists(qEnvironmentVariable("RD_AUDIO_TEST_GO_FILE"))) {
          return;
        }
        go_wait->stop();
        if(tracker) {
          widget.d_log_view->selectRow(voice_line);
          require(widget.d_track_line==voice_line&&
                  widget.d_loglines[1]->source()==RDLogLine::Tracker,
                  "select saved voice for tracker preview");
          widget.playData();
        }
        else {
          RDEventPlayer *event_player=new RDEventPlayer(rda->ripc(),&widget);
          RDLogPlay *play=new RDLogPlay(0,event_player,false,&widget);
          int cards[2]={0,0},ports[2]={0,1};
          QString labels[2],rml[2];
          play->setChannels(cards,ports,labels,rml,rml);
          play->setOpMode(RDAirPlayConf::Auto);
          play->setLogName(logname);
          play->load();
          require(play->lineCount()==4,"load recorded Auto log");
          play->makeNext(0);
          require(play->StartEvent(0,RDLogLine::Play,0,RDLogLine::StartManual),
                  "start recorded voice Auto log");
        }
        QTimer::singleShot(playback_ms,&loop,&QEventLoop::quit);
      });
      go_wait->start();
    });
    save_wait.start();
    QTimer::singleShot(voice_end+playback_ms+20000,&loop,&QEventLoop::quit);
    loop.exec();
    require(QFile::exists(qEnvironmentVariable("RD_AUDIO_TEST_GO_FILE")),
            "recording test timed out waiting for capture start");
    widget.unload();
  }
  else if(mode=="tracker") {
    QTimer::singleShot(playback_ms,&loop,&QEventLoop::quit);
    QString import_path;
    RDTrackerWidget widget(&import_path);
    widget.d_log_lock=NULL; // Normally assigned by load(), which this driver bypasses.
    RDLogLine empty;
    widget.d_loglines[0]=&empty;
    widget.d_loglines[1]=&voice;
    widget.d_loglines[2]=&music;
    widget.d_wave_name[1]="999997_001.wav";
    widget.d_wave_name[2]="999998_001.wav";
    widget.d_deck_state=RDTrackerWidget::DeckIdle;
    for(int i=0;i<3;i++) {
      widget.d_deck[i]->setCard(0);
      widget.d_deck[i]->setPort(0);
      // Waveform/UI completion requires a loaded editor model; the actual
      // segueStartData -> StartNext playback path remains connected.
      QObject::disconnect(widget.d_deck[i],SIGNAL(stateChanged(int,RDPlayDeck::State)),
                          &widget,SLOT(stateChangedData(int,RDPlayDeck::State)));
    }
    require(widget.d_deck[1]->setCart(&voice,true),"prepare preview voice");
    widget.d_deck[1]->play(0);
    loop.exec();
    widget.stopData();
  }
  else {
    QTimer::singleShot(playback_ms,&loop,&QEventLoop::quit);
    RDEventPlayer event_player(rda->ripc());
    RDLogPlay play(0,&event_player,false,NULL);
    int cards[2]={0,0},ports[2]={0,0};
    if(overlap) ports[1]=1;
    QString labels[2],rml[2];
    play.setChannels(cards,ports,labels,rml,rml);
    play.setOpMode(RDAirPlayConf::Auto);
    if(overlap) {
      play.setLogName(logname);
      play.load();
      require(play.lineCount()==3,"load complete Auto log");
      QTimer::singleShot(1500,&play,[&play]() {
        require(play.runningEvents(NULL)==3,"three decks must overlap before refresh");
        require(play.refresh(),"refresh log during three-deck overlap");
        require(play.runningEvents(NULL)==3,"refresh must preserve running decks");
      });
    }
    else {
      play.RDLogModel::insert(0,2);
      *play.logLine(0)=voice;
      *play.logLine(1)=music;
    }
    play.makeNext(0);
    require(play.StartEvent(0,RDLogLine::Play,0,RDLogLine::StartManual),
            "prepare on-air voice");
    loop.exec();
    play.stop(true);
  }
  return 0;
}

int main(int argc,char **argv)
{
  const QString database=qEnvironmentVariable("RD_TEST_DATABASE");
  const QString mode=qEnvironmentVariable("RD_AUDIO_TEST_MODE");
  const int voice_end=qEnvironmentVariableIntValue("RD_AUDIO_TEST_VOICE_END");
  bool segue_end_set=false;
  int voice_segue_end=qEnvironmentVariableIntValue("RD_AUDIO_TEST_VOICE_SEGUE_END",&segue_end_set);
  if(!segue_end_set) voice_segue_end=voice_end;
  if(!database.startsWith("rivendell_test_")||
     (mode!="tracker"&&mode!="airplay"&&mode!="airplay-overlap"&&
      mode!="record-tracker"&&mode!="record-airplay")||
     voice_end<1000||voice_end>60000||voice_segue_end<=500||voice_segue_end>voice_end) return 77;
  RDConfig config;
  config.load();
  require(config.mysqlDbname()==database,"rd.conf must select the test database");
  require(config.audioStoreCaeHostname()=="localhost"||
          config.audioStoreCaeHostname()=="127.0.0.1",
          "CAE must be local to the isolated test environment");
  QApplication app(argc,argv);
  rda=new RDApplication("voicetrack_audio_test","voicetrack_audio_test","",false,NULL);
  QString error;
  require(rda->open(&error,NULL,false,false),error);
  rda->user()->setName("voice_audio_test");
  QTcpServer ripc_server;
  require(ripc_server.listen(QHostAddress::LocalHost,0),
          "open local RIPC test listener");
  rda->ripc()->connectHost("127.0.0.1",ripc_server.serverPort(),
                           rda->config()->password());
  QCoreApplication::processEvents();
  require(rda->cae()->connectHost(&error),error);
  RDVoiceTrackAudioTest test;
  return test.run(mode,voice_end,voice_segue_end);
}
