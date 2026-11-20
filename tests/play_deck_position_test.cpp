// Reused playback decks must not seek a new song using an old clock.
// Uses real Qt timers and RDPlayDeck, with no CAE or database connection.
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <stdio.h>

#include <rdcae.h>
#include <rdconfig.h>
#include <rdlog_line.h>
#include <rdplay_deck.h>

class RDPlayDeckPositionTest
{
 public:
  int run(RDCae *cae);
 private:
  void wait(int msecs);
};

void RDPlayDeckPositionTest::wait(int msecs)
{
  QEventLoop loop;
  QTimer::singleShot(msecs,&loop,SLOT(quit()));
  loop.exec();
}

int RDPlayDeckPositionTest::run(RDCae *cae)
{
  int failures=0;
  int checks=0;
  auto check=[&](bool condition,const char *message) {
    checks++;
    if(!condition) {
      fprintf(stderr,"FAIL: %s\n",message);
      failures++;
    }
  };
  const int offsets[]={185313,177447,202155,177348,178541,202245};
  for(int offset:offsets) {
    RDPlayDeck deck(cae,623);
    deck.play_serial=42;
    deck.play_start_position=0;
    deck.play_start_time=QTime::currentTime().addMSecs(-offset);
    deck.play_current_position=offset;
    deck.play_state=RDPlayDeck::Playing;
    deck.playingData(42);
    check(deck.play_position_timer->isActive(),"old deck timer starts");

    // Exactly the disconnect/reset ordering used by FreePlayDeck().
    deck.disconnect();
    deck.reset();
    check(!deck.play_position_timer->isActive(),
          "reset stops the old deck position timer");
    deck.setId(625);
    RDLogLine incoming;
    incoming.setPlayPosition(0);
    QObject::connect(&deck,&RDPlayDeck::position,&deck,
      [&](int id,int pos) {
        if(id==625 && pos<=241110) {
          incoming.setPlayPosition(pos);
        }
      });
    wait(2*POSITION_INTERVAL+30);
    check(incoming.playPosition()==0,
          "reused deck leaves the incoming song at its beginning");
    if(incoming.playPosition()!=0) {
      fprintf(stderr,"old clock=%d incoming position=%u\n",offset,
              incoming.playPosition());
    }
    deck.play_position_timer->stop();
  }

  // Clear and cancelled loads share the cleanup path with reset.
  for(int action=0;action<2;action++) {
    RDPlayDeck deck(cae,10);
    deck.play_serial=43;
    deck.play_start_position=12000;
    deck.play_start_time=QTime::currentTime();
    deck.play_state=RDPlayDeck::Stopped;
    deck.play_position_timer->start(POSITION_INTERVAL);
    if(action==0) {
      deck.clear();
    }
    else {
      deck.cancelLoad();
    }
    check(!deck.play_position_timer->isActive(),
          "clear/cancel stops position reporting");
    deck.play_position_timer->stop();
  }

  // Legitimate progress, fades and a selected resume/cue position survive.
  for(int state: {int(RDPlayDeck::Playing),int(RDPlayDeck::Stopping)}) {
    RDPlayDeck deck(cae,11);
    deck.play_serial=44;
    deck.play_start_position=12000;
    deck.play_last_start_position=12000;
    deck.play_start_time=QTime::currentTime();
    deck.play_state=RDPlayDeck::State(state);
    int reported=-1;
    QObject::connect(&deck,&RDPlayDeck::position,&deck,
      [&](int,int pos) {reported=pos;});
    deck.playingData(44);
    wait(2*POSITION_INTERVAL+30);
    check(reported>=12000 && reported<13000,
          "active/fading playback reports from the selected cue");
    deck.pause_called=true;
    deck.playStoppedData(44);
    check(deck.state()==RDPlayDeck::Paused &&
          !deck.play_position_timer->isActive(),
          "pause stops reporting without losing paused state");
    check(deck.currentPosition()==reported+POSITION_INTERVAL &&
          deck.lastStartPosition()==12000,
          "intentional resume position remains available");
    deck.play_state=RDPlayDeck::Stopped;
  }
  printf("play_deck_position_test: %d checks, %d failures\n",checks,failures);
  return failures==0?0:1;
}

int main(int argc,char *argv[])
{
  QCoreApplication app(argc,argv);
  RDConfig config;
  RDCae cae(NULL,&config);
  RDPlayDeckPositionTest test;
  return test.run(&cae);
}
