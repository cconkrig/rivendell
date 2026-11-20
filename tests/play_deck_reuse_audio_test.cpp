// Full-duration playback through a private CAE and dummy JACK server.
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <stdio.h>
#include <rdapplication.h>
#include <rdconfig.h>
#include <rdlogplay.h>
#include <rdplay_deck.h>

class RDLogPlayLoadGateTest
{
 public:
  int run();
 private:
  void wait(int msecs);
};

void RDLogPlayLoadGateTest::wait(int msecs)
{
  QEventLoop loop;
  QTimer::singleShot(msecs,&loop,SLOT(quit()));
  loop.exec();
}

int RDLogPlayLoadGateTest::run()
{
  if(qgetenv("RD_POSITION_AUDIO_ISOLATED")!="yes") {
    return 77;
  }
  RDConfig config;
  config.load();
  if(config.mysqlDbname()!="rivendell_test_position") {
    return 77;
  }
  QString error;
  rda=new RDApplication("play_deck_reuse_audio_test","Position audio test",
                        "",false,NULL);
  if(!rda->open(&error,NULL,false,false)||!rda->cae()->connectHost(&error)) {
    fprintf(stderr,"audio fixture connection failed: %s\n",
            error.toUtf8().constData());
    return 1;
  }
  wait(500);
  RDEventPlayer events(rda->ripc());
  RDLogPlay play(0,&events,false,NULL);
  int cards[2]={0,0};
  int ports[2]={0,1};
  QString labels[2],rml[2];
  play.setChannels(cards,ports,labels,rml,rml);
  play.setOpMode(RDAirPlayConf::Auto);
  play.setLogName("position-fixture");
  play.load();
  RDLogLine *line=play.logLine(0);
  if(line==NULL||line->state()!=RDLogLine::Ok) {
    fprintf(stderr,"audio fixture log not playable\n");
    return 1;
  }
  RDPlayDeck *old=play.GetPlayDeck();
  old->play_serial=9900;
  old->play_state=RDPlayDeck::Playing;
  old->play_start_position=0;
  old->play_start_time=QTime::currentTime().addMSecs(-202245);
  old->playingData(9900);
  play.FreePlayDeck(old);
  if(!play.StartEvent(0,RDLogLine::Play,0,RDLogLine::StartManual)) {
    return 1;
  }
  QElapsedTimer elapsed;
  elapsed.start();
  while(line->status()!=RDLogLine::Playing&&elapsed.elapsed()<10000) {
    wait(10);
  }
  RDPlayDeck *deck=(RDPlayDeck *)line->playDeck();
  if(line->status()!=RDLogLine::Playing||deck==NULL||
     deck->lastStartPosition()!=0) {
    fprintf(stderr,"audio fixture did not start from zero\n");
    return 1;
  }
  printf("AUDIO START: offset=0, full duration=%d ms\n",
         line->effectiveLength());
  fflush(stdout);
  elapsed.restart();
  while(line->status()==RDLogLine::Playing&&elapsed.elapsed()<250000) {
    wait(20);
  }
  int duration=elapsed.elapsed();
  // The runner verifies duration in recorded samples; dummy JACK pacing
  // is independent of the host clock. This driver requires a natural end.
  if(line->status()!=RDLogLine::Finished) {
    fprintf(stderr,"unexpected audio end: status=%d elapsed=%d ms\n",
            int(line->status()),duration);
    return 1;
  }
  printf("AUDIO NATURAL END: elapsed=%d ms; full song completed\n",duration);
  return 0;
}

int main(int argc,char *argv[])
{
  QApplication app(argc,argv);
  RDLogPlayLoadGateTest test;
  return test.run();
}
