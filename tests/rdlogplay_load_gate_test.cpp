// Regression coverage for RDLogPlay's asynchronous CAE load gate.
#include <QApplication>
#include <QEventLoop>
#include <QTimer>

#include <stdlib.h>

#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <rdapplication.h>
#include <rdcae.h>
#include <rdconfig.h>
#include <rdlogplay.h>
#include <rdplay_deck.h>
#include <rddb.h>

class RDLogPlayLoadGateTest
{
 public:
  int run();
 private:
  int firstPlayable(RDLogPlay *play,int after=-1) const;
  bool require(bool condition,const char *message) const;
  QString readCommands(int fd) const;
  bool checkReusedPosition(RDLogPlay *play,const RDLogLine &audio,
                           int fd) const;
  bool checkBoundaries(RDLogPlay *play,const RDLogLine &audio) const;
  bool checkMakeNext(RDLogPlay *play,const RDLogLine &audio,int fd) const;
  bool StartMacro(RDLogPlay *play,int line,int next,int delay) const;
  bool CheckStoppedMacro(RDLogPlay *play,int line,int next) const;
  bool CheckMacroAdvance(RDLogPlay *play,int line,int next,int fd) const;
  bool CheckAbandonedLoad(RDLogPlay *play,int line,int next,int fd) const;
  bool CheckEdits(RDLogPlay *play,int fd) const;
  bool CheckSaves(RDLogPlay *play) const;
  bool CheckFades(RDLogPlay *play,int fd) const;
};

bool RDLogPlayLoadGateTest::require(bool condition,const char *message) const
{
  if(!condition) {
    fprintf(stderr,"rdlogplay_load_gate_test: %s\n",message);
  }
  return condition;
}

QString RDLogPlayLoadGateTest::readCommands(int fd) const
{
  QByteArray commands;
  char buffer[1024];
  int n=0;
  while((n=read(fd,buffer,sizeof(buffer)))>0) {
    commands.append(buffer,n);
  }
  return QString::fromUtf8(commands);
}

int RDLogPlayLoadGateTest::firstPlayable(RDLogPlay *play,int after) const
{
  for(int i=after+1;i<play->lineCount();i++) {
    RDLogLine *line=play->logLine(i);
    if((line!=NULL)&&(line->type()==RDLogLine::Cart)&&
       (line->state()==RDLogLine::Ok)&&
       (line->status()==RDLogLine::Scheduled)) {
      return i;
    }
  }
  return -1;
}

bool RDLogPlayLoadGateTest::checkReusedPosition(RDLogPlay *play,
                                               const RDLogLine &audio,
                                               int fd) const
{
  const int first=play->lineCount();
  play->RDLogModel::insert(first,1);
  const int offsets[]={185313,177447,202155,177348,178541,202245};
  for(int offset:offsets) {
    *play->logLine(first)=audio;
    RDLogLine *line=play->logLine(first);
    line->setId(920001);
    line->setPlayDeck(NULL);
    line->setPlayPosition(0);
    line->setStatus(RDLogLine::Scheduled);
    line->setTimeType(RDLogLine::Relative);
    line->setTransType(RDLogLine::Stop);
    play->makeNext(first);
    RDPlayDeck *old=play->GetPlayDeck();
    old->play_serial=9900;
    old->play_state=RDPlayDeck::Playing;
    old->play_start_position=0;
    old->play_start_time=QTime::currentTime().addMSecs(-offset);
    old->playingData(9900);
    play->FreePlayDeck(old);
    readCommands(fd);
    if(!require(play->StartEvent(first,RDLogLine::Play,0,
                                RDLogLine::StartManual),
                "could not load the recycled-deck target")) {
      return false;
    }
    unsigned serial=play->play_pending_loads.firstKey();
    QEventLoop loop;
    QTimer::singleShot(2*POSITION_INTERVAL+30,&loop,SLOT(quit()));
    loop.exec();  // Delay LP+ across real position-timer ticks.
    if(!require(line->playPosition()==0,
                "old deck timer sought the waiting song into its tail")) {
      fprintf(stderr,"old clock=%d incoming position=%u\n",offset,
              line->playPosition());
      return false;
    }
    readCommands(fd);
    play->playLoadedData(serial);
    QString commands=readCommands(fd);
    const QString seek=QString::asprintf("PP %u %d!",serial,line->startPoint());
    const QString full=QString::asprintf("PY %u %d ",serial,
                                        line->effectiveLength());
    if(!require(commands.contains(seek)&&commands.contains(full),
                "recycled deck did not request the full song from its start")) {
      fprintf(stderr,"commands: %s\n",commands.toUtf8().constData());
      return false;
    }
    RDPlayDeck *deck=(RDPlayDeck *)line->playDeck();
    play->FreePlayDeck(deck);
    line->setPlayDeck(NULL);
    line->setStatus(RDLogLine::Finished);
    readCommands(fd);
  }
  play->remove(first,1,false);
  printf("Recycled-deck full-song regression: six incident offsets passed\n");
  return true;
}


bool RDLogPlayLoadGateTest::checkBoundaries(RDLogPlay *play,
                                           const RDLogLine &audio) const
{
  const int first=play->lineCount();
  play->RDLogModel::insert(first,3);
  auto reset=[&]() {
    play->CancelPendingPlayLoads();
    for(int i=0;i<3;i++) {
      *play->logLine(first+i)=audio;
      play->logLine(first+i)->setId(900001+i);
      play->logLine(first+i)->setPlayDeck(NULL);
      play->logLine(first+i)->setStatus(RDLogLine::Scheduled);
      play->logLine(first+i)->setTimeType(RDLogLine::Relative);
      play->logLine(first+i)->setTransType(RDLogLine::Segue);
      play->logLine(first+i)->setGraceTime(0);
    }
    play->logLine(first)->setType(RDLogLine::Track);
    play->logLine(first+1)->setType(RDLogLine::Track);
  };
  for(int type=0;type<2;type++) {
    for(int boundary=0;boundary<2;boundary++) {
      reset();
      RDLogLine *line=play->logLine(first);
      if(type==1) {
        line->setType(RDLogLine::Cart);
        line->setCartNumber(0);  // No playable cut.
      }
      line->setTransType(boundary==0?RDLogLine::Stop:RDLogLine::Segue);
      line->setTimeType(boundary==1?RDLogLine::Hard:RDLogLine::Relative);
      int next=first;
      if(!require(!play->GetNextPlayable(&next,true)&&
                  line->status()==RDLogLine::Scheduled&&play->nextLine()==first,
                  "automatic skip consumed an initial STOP/hard boundary")) {
        return false;
      }
    }
  }
  for(int transition=0;transition<2;transition++) {
    reset();
    const RDLogLine::TransType expected=transition==0?RDLogLine::Play:RDLogLine::Segue;
    play->logLine(first+2)->setTransType(expected);
    int next=first;
    if(!require(play->GetNextPlayable(&next,true)&&next==first+2&&
                play->logLine(next)->transType()==expected,
                "consecutive unrecorded tracks changed the effective transition")) {
      return false;
    }
  }
  for(int boundary=0;boundary<2;boundary++) {
    reset();
    play->logLine(first)->setTimeType(RDLogLine::Hard);
    play->logLine(first+1)->setTransType(boundary==0?RDLogLine::Stop:RDLogLine::Segue);
    play->logLine(first+1)->setTimeType(boundary==1?RDLogLine::Hard:RDLogLine::Relative);
    int next=first;
    if(!require(!play->GetNextPlayable(&next,true,true)&&
                play->nextLine()==first+1,
                "forced initial start crossed a later STOP/hard boundary")) {
      return false;
    }
  }
  for(int grace=0;grace<2;grace++) {
    reset();
    // A due hard marker may resolve to the audio after it. The actual due
    // callback must start that resolved line, never the skipped marker.
    play->logLine(first)->setTimeType(RDLogLine::Hard);
    play->play_trans_line=first;
    play->play_grace_line=first;
    play->play_trans_length=0;
    if(grace==0) {
      play->transTimerData();
    }
    else {
      play->graceTimerData();
    }
    if(!require(play->play_pending_loads.size()==1&&
                play->play_pending_loads.first().line==first+2,
                "due hard/grace callback failed to load the resolved audio")) {
      return false;
    }
  }
  play->CancelPendingPlayLoads();
  play->remove(first,3,false);
  return true;
}

bool RDLogPlayLoadGateTest::checkMakeNext(RDLogPlay *play,
                                         const RDLogLine &audio,int fd) const
{
  const int first=play->lineCount();
  play->RDLogModel::insert(first,5);
  for(int scenario=0;scenario<4;scenario++) {
    for(int i=0;i<5;i++) {
      *play->logLine(first+i)=audio;
      play->logLine(first+i)->setId(910001+i);
      play->logLine(first+i)->setPlayDeck(NULL);
      play->logLine(first+i)->setStatus(RDLogLine::Scheduled);
      play->logLine(first+i)->setTimeType(RDLogLine::Relative);
      play->logLine(first+i)->setTransType(RDLogLine::Segue);
    }
    RDLogLine *timed=play->logLine(first+2);
    timed->setTimeType(RDLogLine::Hard);
    timed->setGraceTime(scenario==3 ? 30000 : -1);
    timed->setTransType(scenario==1 ? RDLogLine::Play : RDLogLine::Segue);
    timed->setStartTime(RDLogLine::Logged,QTime(0,0));
    play->logLine(first+3)->setType(RDLogLine::Track);
    play->makeNext(first);
    if(!require(play->StartEvent(first,RDLogLine::Play,0,RDLogLine::StartManual),
                "could not load the song before Make Next")) {
      return false;
    }
    unsigned outgoing=play->play_pending_loads.firstKey();
    play->playLoadedData(outgoing);
    rda->cae()->DispatchCommand(QString::asprintf("PY %u 0 0 0 +",outgoing));
    if(scenario==3) {
      play->makeNext(first+2);
    }
    play->play_trans_line=first+2;
    readCommands(fd);
    play->transTimerData();
    QString commands=readCommands(fd);
    if(!require((scenario==3 ? play->play_grace_timer->isActive() :
                 play->nextLine()==first+2)&&
                play->logLine(first)->status()==RDLogLine::Playing&&
                play->play_pending_loads.isEmpty()&&
                !commands.contains(QString::asprintf("SP %u",outgoing))&&
                !commands.contains(QString::asprintf("FV %u",outgoing)),
                "Make Next interrupted the outgoing song")) {
      return false;
    }
    if(scenario==2) {
      play->segueStartData(first);
    }
    else {
      play->Finished(first);
    }
    if(!require(play->play_pending_loads.size()==1&&
                play->play_pending_loads.first().line==first+2,
                "Make Next stalled at the outgoing finish/segue")) {
      return false;
    }
    unsigned incoming=play->play_pending_loads.firstKey();
    play->playLoadedData(incoming);
    rda->cae()->DispatchCommand(QString::asprintf("PY %u 0 0 0 +",incoming));
    if(scenario==2) {
      play->Stopped(first);
    }
    if(!require(timed->status()==RDLogLine::Playing&&
                play->nextLine()==first+3&&
                play->logLine(first+1)->status()==RDLogLine::Scheduled,
                "Make Next did not start its cued entry")) {
      return false;
    }
    play->Finished(first+2);
    if(!require(play->play_pending_loads.size()==1&&
                play->play_pending_loads.first().line==first+4&&
                play->logLine(first+3)->status()==RDLogLine::Finished,
                "automatic playback did not skip the following unrecorded track")) {
      return false;
    }
    play->CancelPendingPlayLoads();
    readCommands(fd);
  }
  play->remove(first,5,false);
  return true;
}


bool RDLogPlayLoadGateTest::StartMacro(RDLogPlay *play,int line,int next,
                                      int delay) const
{
  // Use a real sleeping macro without sending RML or changing the library.
  RDLogLine *ll=play->logLine(line);
  ll->setType(RDLogLine::Macro);
  ll->setCartType(RDCart::Macro);
  play->makeNext(next);
  if(!play->play_macro_deck->load(QString::asprintf("SP %d!",delay))) {
    return false;
  }
  play->play_macro_deck->setLine(line);
  play->play_macro_deck->exec();
  return require(play->play_macro_running&&
                 (ll->status()==RDLogLine::Playing),"macro did not start");
}


bool RDLogPlayLoadGateTest::CheckStoppedMacro(RDLogPlay *play,int line,
                                             int next) const
{
  for(int scenario=0;scenario<3;scenario++) {
    if(!StartMacro(play,line,next,60000)) {
      return false;
    }
    int reloads=0;
    QObject scope;
    QObject::connect(play,&RDLogPlay::reloaded,&scope,[&]() { ++reloads; });
    if(scenario!=0) {
      play->refresh();
      play->refresh();
      if(!require((reloads==0)&&play->play_refresh_pending,
                  "refresh ran during a sleeping macro")) {
        return false;
      }
    }
    play->stop(true,0,3000);
    if(scenario==2) {
      // A full reload supersedes a refresh queued for the previous log.
      play->load();
    }
    QCoreApplication::processEvents();
    if(scenario==0) {
      if(play->play_log->autoRefresh()) {
        play->play_modified_datetime=play->play_modified_datetime.addSecs(-1);
        RDNotification notify(RDNotification::LogType,
                              RDNotification::ModifyAction,play->logName());
        play->notificationReceivedData(&notify);
      }
      else {
        play->refresh();
      }
    }
    if(!require(!play->play_macro_running&&!play->play_refresh_pending&&
                (reloads==1),"stopping a macro blocked log refresh")||
       !require(play->play_pending_loads.isEmpty()&&!play->running()&&
                ((scenario==2)||(play->nextLine()==next)),
                "stopping a macro advanced audio")) {
      return false;
    }
    play->load();
  }
  return true;
}


bool RDLogPlayLoadGateTest::CheckMacroAdvance(RDLogPlay *play,int line,
                                             int next,int fd) const
{
  int reloads=0;
  QEventLoop loop;
  QObject::connect(play,&RDLogPlay::reloaded,&loop,[&]() { ++reloads; });
  QObject::connect(play->play_macro_deck,SIGNAL(finished()),
                   &loop,SLOT(quit()));
  readCommands(fd);
  play->logLine(next)->setTransType(RDLogLine::Segue);
  if(!StartMacro(play,line,next,10)) {
    return false;
  }
  play->refresh();
  QTimer::singleShot(2000,&loop,SLOT(quit()));
  loop.exec();
  QCoreApplication::processEvents();
  if(!require(!play->play_macro_running&&(reloads==0)&&
              (play->play_pending_loads.size()==1)&&
              (play->play_pending_loads.first().line==next),
              "macro refresh cancelled the incoming cart")) {
    return false;
  }

  // Keep CAE waiting across another refresh, then acknowledge the load.
  unsigned serial=play->play_pending_loads.firstKey();
  play->refresh();
  QCoreApplication::processEvents();
  QString commands=readCommands(fd);
  if(!require((reloads==0)&&play->play_pending_loads.contains(serial)&&
              (commands.count("LP ")==1)&&!commands.contains("UP ")&&
              !commands.contains("PY "),"refresh interrupted a pending LP")) {
    return false;
  }
  QString reply=QString::asprintf("LP %u 0 0 TEST +",serial);
  rda->cae()->DispatchCommand(reply);
  rda->cae()->DispatchCommand(reply);
  QCoreApplication::processEvents();
  commands=readCommands(fd);
  if(!require((reloads==1)&&!play->play_refresh_pending&&
              play->play_pending_loads.isEmpty()&&
              (play->logLine(next)->status()==RDLogLine::Playing)&&
              (commands.count(QString::asprintf("PY %u ",serial))==1)&&
              !commands.contains("UP ")&&!commands.contains("SP "),
              "deferred refresh did not preserve one audio start")) {
    return false;
  }
  play->Stopped(next);
  play->load();
  return true;
}


bool RDLogPlayLoadGateTest::CheckAbandonedLoad(RDLogPlay *play,int line,
                                              int next,int fd) const
{
  for(int scenario=0;scenario<4;scenario++) {
    int reloads=0;
    QObject scope;
    QObject::connect(play,&RDLogPlay::reloaded,&scope,[&]() { ++reloads; });
    play->makeNext(next);
    if(!require(play->StartEvent(next,RDLogLine::Play,0,
                                 RDLogLine::StartManual)&&
                (play->play_pending_loads.size()==1),"missing pending LP")) {
      return false;
    }
    unsigned serial=play->play_pending_loads.firstKey();
    readCommands(fd);
    play->refresh();
    if(!require((reloads==0)&&play->play_refresh_pending,
                "refresh bypassed a pending load")) {
      return false;
    }
    switch(scenario) {
    case 0:
      play->playLoadFailedData(serial);
      break;

    case 1:
      play->playLoadTimeoutData(serial);
      break;

    case 2:
      play->makeNext(line);
      break;

    case 3:
      play->caeConnectionData(false);
      break;
    }
    QCoreApplication::processEvents();
    play->playLoadedData(serial);
    if(!require((reloads==1)&&!play->play_refresh_pending&&
                play->play_pending_loads.isEmpty()&&!play->running()&&
                !readCommands(fd).contains("PY ")&&
                ((scenario!=2)||(play->nextLine()==line)),
                "abandoned LP blocked refresh or started stale audio")) {
      return false;
    }
    play->load();
  }
  return true;
}


bool RDLogPlayLoadGateTest::CheckEdits(RDLogPlay *play,int fd) const
{
  for(int remove_target=0;remove_target<2;remove_target++) {
    play->insert(2,810010,RDLogLine::Play,RDLogLine::Play);
    play->logLine(0)->setStatus(RDLogLine::Finished);
    play->makeNext(1);
    readCommands(fd);
    play->FinishEvent(0);
    if(!require(play->play_pending_loads.size()==1,"no incoming audio")) {
      return false;
    }
    unsigned serial=play->play_pending_loads.firstKey();
    play->remove(2,1);
    play->insert(1,810010,RDLogLine::Play,RDLogLine::Play);
    play->insert(0,810010,RDLogLine::Play,RDLogLine::Play);
    play->remove(0,1);
    play->move(2,1);
    play->move(0,2);
    play->remove(1,2);
    if(!require(play->play_pending_loads.contains(serial)&&
                (play->play_pending_loads[serial].line==0)&&
                (play->play_pending_loads[serial].deck->id()==0)&&
                (play->nextLine()==0)&&(play->logLine(0)->id()==1),
                "row edit lost the pending audio target")) {
      return false;
    }
    if(remove_target) {
      play->remove(0,1);
    }
    rda->cae()->DispatchCommand(QString::asprintf("LP %u 0 0 TEST +",serial));
    QCoreApplication::processEvents();
    QString commands=readCommands(fd);
    if(!require(play->play_pending_loads.isEmpty()&&
                (commands.count(QString::asprintf("UP %u!",serial))==
                 remove_target)&&
                (commands.count(QString::asprintf("PY %u ",serial))==
                 1-remove_target)&&(play->running()==1-remove_target),
                "wrong audio start or unload after editing a pending LP")) {
      return false;
    }
    if(!remove_target) {
      play->Stopped(0);
    }
    play->load();
  }

  if(!StartMacro(play,0,1,60000)) {
    return false;
  }
  play->insert(2,810010,RDLogLine::Play,RDLogLine::Play);
  if(!require(play->play_macro_deck->line()==0,
              "insert after a macro moved its deck")) {
    return false;
  }
  RDLogLine copy=*play->logLine(2);
  play->insert(0,&copy);
  play->remove(3,1);
  play->move(2,1);
  if(!require(play->play_macro_deck->line()==2,
              "macro lost its row during remove or move")) {
    return false;
  }
  play->stop(true,0,0);
  if(!require(!play->play_macro_running&&
              (play->logLine(2)->status()==RDLogLine::Finished)&&
              (play->logLine(1)->status()==RDLogLine::Scheduled),
              "macro stop finished the wrong row")) {
    return false;
  }
  play->load();
  return true;
}


bool RDLogPlayLoadGateTest::CheckSaves(RDLogPlay *play) const
{
  RDLogModel editor;
  editor.setLogName(play->logName());
  if(editor.load()!=2) {
    return false;
  }
  RDNotification notify(RDNotification::LogType,RDNotification::ModifyAction,
                        play->logName());
  QDateTime base=play->play_log->modifiedDatetime().addSecs(10);
  play->makeNext(0);
  if(!play->StartEvent(0,RDLogLine::Play,0,RDLogLine::StartManual)||
     (play->play_pending_loads.size()!=1)) {
    return false;
  }
  unsigned serial=play->play_pending_loads.firstKey();
  play->playLoadedData(serial);
  QObject *deck=play->logLine(0)->playDeck();
  int reloads=0;
  QObject receiver;
  QObject::connect(play,&RDLogPlay::reloaded,&receiver,[&]() { reloads++; });
  for(int i=0;i<3;i++) {
    RDLogLine::TransType type=i==0?RDLogLine::Segue:RDLogLine::Stop;
    if(i==2) {
      type=RDLogLine::Play;
    }
    editor.logLine(1)->setTransType(type);
    if(!editor.save(rda->config(),true,i==2?1:-1)) {
      return false;
    }
    play->play_log->setModifiedDatetime(base.addMSecs(100+400*i));
    if(!require(play->isRefreshable(),"poll missed a same-second save")) {
      return false;
    }
    if(i==1) {
      // The playing callback polls the log before a notification arrives.
      rda->cae()->DispatchCommand(QString::asprintf("PY %u 0 0 0 +",serial));
    }
    else {
      play->notificationReceivedData(&notify);
    }
    play->notificationReceivedData(&notify);
    if(!require((reloads==i+1)&&!play->isRefreshable()&&
                (play->logLine(0)->playDeck()==deck)&&
                (play->logLine(0)->status()==RDLogLine::Playing)&&
                (play->nextLine()==1)&&
                (play->lineCount()==2)&&(play->logLine(1)->transType()==type),
                "same-second save missed or notification replayed")) {
      return false;
    }
  }
  play->Stopped(0);
  play->load();
  return true;
}


bool RDLogPlayLoadGateTest::CheckFades(RDLogPlay *play,int fd) const
{
  RDAirPlayConf *conf=rda->airplayConf();
  RDLogPlay aux(1,play->play_event_player,false,NULL);
  const QString station=rda->station()->name();
  auto notify=[&](const QString &host,RDNotification::Action action) {
    RDNotification sent(RDNotification::AirPlayConfType,action,host);
    RDNotification received;
    if(!received.read(sent.write())||received.id().toString()!=host) {
      return false;
    }
    rda->ripc()->notificationReceived(&received);
    return true;
  };
  QString error;
  if(!require(play->play_auto_segue_fade==1500,"default fade")||
     !conf->setAutomaticSegueFade(725,&error)||
     !require(conf->automaticSegueFade()==725,"saved fade")||
     !require(!conf->setAutomaticSegueFade(-1,&error),"negative fade")||
     !notify("Other host!",RDNotification::ModifyAction)||
     !notify(station,RDNotification::DeleteAction)||
     !require(play->play_auto_segue_fade==1500&&
              aux.play_auto_segue_fade==1500,
              "ignore other hosts and non-modify settings notifications")) {
    return false;
  }

  const int first=play->lineCount();
  const RDLogLine song=*play->logLine(0);
  play->RDLogModel::insert(first,2);
  for(int test=0;test<15;test++) {
    RDLogLine *out=play->logLine(first);
    RDLogLine *in=play->logLine(first+1);
    for(int i=0;i<2;i++) {
      RDLogLine *line=play->logLine(first+i);
      *line=song;
      line->setId(950000+i);
      line->setPlayDeck(NULL);
      line->setStatus(RDLogLine::Scheduled);
      line->setSource(RDLogLine::Music);
      line->setTransType(RDLogLine::Segue);
      line->setHasCustomTransition(false);
      line->setSegueGain(RD_FADE_DEPTH);
    }
    RDLogLine::StartSource source=RDLogLine::StartSegue;
    int tail=16680;
    int expected=tail;
    switch(test) {
    case 0:
      expected=1500;
      break;
    case 1:
      expected=tail=650;
      break;
    case 2:
      out->setSource(RDLogLine::Tracker);
      break;
    case 3:
      in->setSource(RDLogLine::Tracker);
      break;
    case 4:
      out->setSegueStartPoint(200000,RDLogLine::LogPointer);
      break;
    case 5:
      in->setFadeupPoint(8500,RDLogLine::LogPointer);
      break;
    case 6:
      out->setDuckDownGain(-1200);
      break;
    case 7:
      in->setDuckUpGain(-1200);
      break;
    case 8:
      out->setSegueGain(0);
      break;
    case 9:
      source=RDLogLine::StartManual;
      break;
    case 10:
      source=RDLogLine::StartTime;
      break;
    case 11:
      expected=725;
      break;
    case 12:
      expected=0;
      break;
    case 13:
      out->setFadedownPoint(224000,RDLogLine::LogPointer);
      break;
    case 14:
      in->setHasCustomTransition(true);
      break;
    }
    play->makeNext(first);
    if(!play->StartEvent(first,RDLogLine::Play,0,RDLogLine::StartManual)) {
      return false;
    }
    unsigned serial=play->play_pending_loads.firstKey();
    play->playLoadedData(serial);
    RDPlayDeck *deck=(RDPlayDeck *)out->playDeck();
    deck->play_fade_timer->start(1000);
    readCommands(fd);
    if(!play->StartEvent(first+1,RDLogLine::Segue,tail,source,-1,tail)) {
      return false;
    }
    if(!require(!deck->play_stop_timer->isActive(),"fade before CAE load")) {
      return false;
    }
    if(test==11||test==12) {
      readCommands(fd);
      const int revision=play->LineRevision();
      const QList<unsigned> pending=play->play_pending_loads.keys();
      if((test==12&&!conf->setAutomaticSegueFade(0,&error))||
         !notify(station,RDNotification::ModifyAction)||
         !require(play->play_auto_segue_fade==expected&&
                  aux.play_auto_segue_fade==expected&&
                  play->LineRevision()==revision&&
                  play->play_pending_loads.keys()==pending&&
                  out->playDeck()==deck&&readCommands(fd).isEmpty(),
                  "live update preserves the log and deck")) {
        return false;
      }
    }
    play->playLoadedData(play->play_pending_loads.firstKey());
    QString commands=readCommands(fd);
    QString fade=QString::asprintf("FV %u ",serial);
    bool valid=expected==0?
      commands.contains(QString::asprintf("SP %u!",serial)):
      (deck->play_stop_timer->isActive()&&
       (deck->play_stop_timer->interval()==expected));
    if(test==8) {
      valid=valid&&!commands.contains(fade);
    }
    if((test==0)||(test==1)||(test==11)) {
      valid=valid&&commands.contains(fade+
        QString::asprintf("-3000 %d!",expected));
    }
    if(expected<tail) {
      valid=valid&&!deck->play_fade_timer->isActive();
    }
    if(!valid) {
      fprintf(stderr,"fade case %d expected %d, got %d: %s\n",test,
              expected,deck->play_stop_timer->interval(),
              commands.toUtf8().constData());
      return false;
    }
    if(test==11&&
       (!conf->setAutomaticSegueFade(475,&error)||
        !notify(station,RDNotification::ModifyAction)||
        !require(deck->play_stop_timer->isActive()&&
                 deck->play_stop_timer->interval()==725&&
                 readCommands(fd).isEmpty(),"running fade stays intact"))) {
      return false;
    }
    if(test==12&&
       (!conf->setAutomaticSegueFade(1500,&error)||
        !notify(station,RDNotification::ModifyAction))) {
      return false;
    }
    for(int i=0;i<2;i++) {
      RDLogLine *line=play->logLine(first+i);
      play->FreePlayDeck((RDPlayDeck *)line->playDeck());
      line->setPlayDeck(NULL);
      line->setStatus(RDLogLine::Finished);
    }
  }
  play->remove(first,2,false);
  play->load();
  const int refresh_interval=60*60*1000;
  QTimer *refresh=NULL;
  for(QTimer *timer : play->findChildren<QTimer *>(
        QString(),Qt::FindDirectChildrenOnly)) {
    if(timer->interval()==refresh_interval) {
      refresh=timer;
      break;
    }
  }
  if(!require(refresh!=NULL,"hourly fade refresh timer")||
     !conf->setAutomaticSegueFade(600,&error)) {
    return false;
  }
  refresh->start(5);
  QEventLoop loop;
  QTimer::singleShot(30,&loop,SLOT(quit()));
  loop.exec();
  refresh->start(refresh_interval);
  return require(play->play_auto_segue_fade==600,
                 "periodic refresh recovers a missed notification")&&
    conf->setAutomaticSegueFade(1500,&error)&&
    notify(station,RDNotification::ModifyAction);
}


int RDLogPlayLoadGateTest::run()
{
  const char *test_database=getenv("RD_TEST_DATABASE");
  if((test_database==NULL)||(QString::fromUtf8(test_database).
	startsWith("rivendell_test_")==false)) {
    fprintf(stderr,"rdlogplay_load_gate_test: RD_TEST_DATABASE must name a test database\n");
    return 77;
  }
  RDConfig config;
  config.load();
  if(config.mysqlDbname()!=QString::fromUtf8(test_database)) {
    fprintf(stderr,"rdlogplay_load_gate_test: rd.conf does not select RD_TEST_DATABASE\n");
    return 77;
  }
  QString err_msg;
  rda=new RDApplication("rdlogplay_load_gate_test","rdlogplay_load_gate_test",
                        "",false,NULL);
  if(!rda->open(&err_msg,NULL,false,false)) {
    fprintf(stderr,"rdlogplay_load_gate_test: %s\n",err_msg.toUtf8().constData());
    return 1;
  }
  int cae_fds[2];
  if(socketpair(AF_UNIX,SOCK_STREAM,0,cae_fds)!=0) {
    perror("rdlogplay_load_gate_test: socketpair");
    return 1;
  }
  close(rda->cae()->cae_socket);
  rda->cae()->cae_socket=cae_fds[0];
  fcntl(cae_fds[1],F_SETFL,fcntl(cae_fds[1],F_GETFL,0)|O_NONBLOCK);

  // Standalone decks retain the legacy hard stop at segue end, while a log
  // deck delegates that decision to RDLogPlay's next-transition policy.
  RDPlayDeck standalone(rda->cae(),91,NULL);
  standalone.play_serial=9101;
  standalone.play_state=RDPlayDeck::Playing;
  standalone.play_point_state[RDPlayDeck::Segue]=true;
  QMetaObject::invokeMethod(&standalone,"pointTimerData",Qt::DirectConnection,
			    Q_ARG(int,(int)RDPlayDeck::Segue));
  if(!require(readCommands(cae_fds[1]).contains("SP 9101"),
	      "standalone deck did not retain segue-end stop")) {
    return 1;
  }
  RDPlayDeck log_owned(rda->cae(),92,NULL);
  log_owned.setStopAtSegueEnd(false);
  log_owned.play_serial=9102;
  log_owned.play_state=RDPlayDeck::Playing;
  log_owned.play_point_state[RDPlayDeck::Segue]=true;
  QMetaObject::invokeMethod(&log_owned,"pointTimerData",Qt::DirectConnection,
			    Q_ARG(int,(int)RDPlayDeck::Segue));
  if(!require(!readCommands(cae_fds[1]).contains("SP 9102"),
	      "log-owned deck stopped at segue end before RDLogPlay policy")) {
    return 1;
  }
  RDSqlQuery q("select `NAME` from `LOGS` order by `NAME`");
  RDEventPlayer event_player(rda->ripc());
  while(q.next()) {
    RDLogPlay play(0,&event_player,false,NULL);
    int stopped_channels=0;
    QObject::connect(&play,&RDLogPlay::channelStopped,
                     [&](int,int,int,int) { ++stopped_channels; });
    int cards[2]={0,0};
    int ports[2]={0,1};
    QString labels[2];
    QString rml[2];
    play.setChannels(cards,ports,labels,rml,rml);
    play.setOpMode(RDAirPlayConf::Auto);
    play.setLogName(q.value(0).toString());
    play.load();
    int current=firstPlayable(&play);
    int target=firstPlayable(&play,current);
    if(target<0) {
      continue;
    }
    if((qgetenv("RD_TEST_DATABASE")=="rivendell_test_position")&&
       (play.logName()=="position-fixture")&&
       (!CheckEdits(&play,cae_fds[1])||!CheckSaves(&play)||
        !CheckFades(&play,cae_fds[1]))) {
      return 1;
    }
    if(!CheckStoppedMacro(&play,current,target)||
       !CheckMacroAdvance(&play,current,target,cae_fds[1])||
       !CheckAbandonedLoad(&play,current,target,cae_fds[1])) {
      return 1;
    }
    RDLogLine target_copy=*play.logLine(target);
    RDLogLine trimmed=target_copy;
    trimmed.setStartPoint(1000,RDLogLine::LogPointer);
    trimmed.setEndPoint(-1,RDLogLine::LogPointer);
    if(!require(trimmed.setEvent(0,RDLogLine::Segue,false)==RDLogLine::Ok&&
                trimmed.effectiveLength()==trimmed.endPoint()-trimmed.startPoint(),
                "one-sided log trim produced an invalid playback duration")) {
      return 1;
    }
    trimmed.loadCart(trimmed.cartNumber(),trimmed.cutNumber());
    if(!require(trimmed.effectiveLength()==trimmed.endPoint()-trimmed.startPoint(),
                "loading a trimmed voicetrack lost its inherited endpoint")) {
      return 1;
    }
    trimmed.setStartPoint(-1,RDLogLine::LogPointer);
    trimmed.setEndPoint(trimmed.endPoint()-1000,RDLogLine::LogPointer);
    if(!require(trimmed.setEvent(0,RDLogLine::Segue,false)==RDLogLine::Ok&&
                trimmed.effectiveLength()==trimmed.endPoint()-trimmed.startPoint(),
                "one-sided end trim lost its inherited start")) {
      return 1;
    }
    trimmed.loadCart(trimmed.cartNumber(),trimmed.cutNumber());
    if(!require(trimmed.effectiveLength()==trimmed.endPoint()-trimmed.startPoint(),
                "loading an end-trimmed line lost its inherited start")) {
      return 1;
    }
    if(!checkReusedPosition(&play,target_copy,cae_fds[1])||
       !checkMakeNext(&play,target_copy,cae_fds[1])||
       !checkBoundaries(&play,target_copy)) {
      return 1;
    }
    stopped_channels=0;

    if(!require(play.StartEvent(current,RDLogLine::Play,0,
                                RDLogLine::StartManual),"could not prepare current cart")||
       !require(play.play_pending_loads.size()==1,"current LP was not pending")) {
      return 1;
    }
    unsigned current_serial=play.play_pending_loads.firstKey();
    play.playLoadedData(current_serial);
    rda->cae()->DispatchCommand(QString::asprintf("PY %u 0 0 0 +",
					       current_serial));
    readCommands(cae_fds[1]);
    if(!require(play.logLine(current)->status()==RDLogLine::Playing,
                "current cart did not start after LP+")||
       !require(((RDPlayDeck *)play.logLine(current)->playDeck())->state()==
		RDPlayDeck::Playing,"current deck did not receive PY+")||
       !require(play.play_pending_loads.isEmpty(),"LP+ did not consume pending request")) {
      return 1;
    }

    if(!require(play.StartEvent(target,RDLogLine::Play,0,
                                RDLogLine::StartManual),"could not prepare rejection target")) {
      return 1;
    }
    unsigned rejected=play.play_pending_loads.firstKey();
    readCommands(cae_fds[1]);
    play.playLoadFailedData(rejected);
    QString rejected_commands=readCommands(cae_fds[1]);
    if(!require(play.logLine(current)->status()==RDLogLine::Playing,
                "rejected LP stopped current cart")||
       !require(play.play_pending_loads.isEmpty(),"rejected LP leaked request")||
       !require(stopped_channels==0,"unstarted load emitted channelStopped")||
       !require(!rejected_commands.contains(QString::asprintf("SP %u",current_serial))&&
                !rejected_commands.contains(QString::asprintf("FV %u",current_serial)),
                "rejected LP sent stop/fade to current cart")) {
      return 1;
    }

    play.StartEvent(target,RDLogLine::Segue,1000,RDLogLine::StartManual);
    unsigned timed_out=play.play_pending_loads.firstKey();
    readCommands(cae_fds[1]);
    play.playLoadTimeoutData((int)timed_out);
    QString timeout_commands=readCommands(cae_fds[1]);
    if(!require(play.logLine(current)->status()==RDLogLine::Playing,
                "timed out LP stopped current cart")||
       !require(!timeout_commands.contains(QString::asprintf("SP %u",current_serial))&&
                !timeout_commands.contains(QString::asprintf("FV %u",current_serial)),
                "timed out LP sent stop/fade to current cart")) {
      return 1;
    }
    play.playLoadedData(timed_out);
    if(!require(play.play_pending_loads.isEmpty(),"stale LP+ recreated request")) {
      return 1;
    }

    play.StartEvent(target,RDLogLine::Play,0,RDLogLine::StartManual);
    unsigned cancelled=play.play_pending_loads.firstKey();
    readCommands(cae_fds[1]);
    play.makeNext(current);
    QString cancelled_commands=readCommands(cae_fds[1]);
    play.playLoadedData(cancelled);
    if(!require(play.play_pending_loads.isEmpty(),"makeNext did not cancel request")||
       !require(play.logLine(current)->status()==RDLogLine::Playing,
                "selection change stopped current cart")||
       !require(!cancelled_commands.contains(QString::asprintf("SP %u",current_serial))&&
                !cancelled_commands.contains(QString::asprintf("FV %u",current_serial)),
                "selection change sent stop/fade to current cart")) {
      return 1;
    }

    // A successful PLAY is the control: it must intentionally stop the
    // current deck, proving the preceding negative assertions are sensitive.
    play.StartEvent(target,RDLogLine::Play,0,RDLogLine::StartManual);
    unsigned success=play.play_pending_loads.firstKey();
    readCommands(cae_fds[1]);
    play.playLoadedData(success);
    QString success_commands=readCommands(cae_fds[1]);
    if(!require(success_commands.contains(QString::asprintf("SP %u",current_serial)),
		"successful PLAY did not stop current deck")) {
	return 1;
    }
    return 0;
  }
  fprintf(stderr,"rdlogplay_load_gate_test: no log with two playable carts\n");
  return 1;
}

int main(int argc,char *argv[])
{
  const char *test_database=getenv("RD_TEST_DATABASE");
  if((test_database==NULL)||(QString::fromUtf8(test_database).
	startsWith("rivendell_test_")==false)) {
    return 77;
  }
  QApplication app(argc,argv,false);
  RDLogPlayLoadGateTest test;
  return test.run();
}
