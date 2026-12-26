// Pure shuffle-bag regressions. Licensed under GPL version 2.
#include <cstdio>
#include <QCoreApplication>
#include <rdschedrotation.h>

static bool Expect(bool value,const char *message)
{
  if(!value) fprintf(stderr,"scheduler_rotation_test: %s\n",message);
  return value;
}

static unsigned Draw(RDSchedRotation *rotation,const QList<unsigned> &members,
                     QHash<unsigned,int> *history,QRandomGenerator *rng)
{
  unsigned cart=rotation->select("main",members,members,*history,rng);
  rotation->consume(cart);
  rotation->setLastSequence(rotation->lastSequence()+1);
  history->insert(cart,rotation->lastSequence());
  return cart;
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  QList<unsigned> members;
  for(unsigned i=1;i<=2000;i++) members << i;
  RDSchedRotation rotation;
  QRandomGenerator rng(87123);
  QHash<unsigned,int> history;
  QList<unsigned> previous;
  for(int round=0;round<3;round++) {
    QList<unsigned> selected;
    QSet<unsigned> unique;
    for(int i=0;i<2000;i++) {
      unsigned cart=Draw(&rotation,members,&history,&rng);
      if(!Expect(cart!=0&&!unique.contains(cart),"no repeats within any rotation")) return 1;
      selected << cart;
      unique.insert(cart);
      if(i==741) {
        QByteArray state=rotation.serialize();
        RDSchedRotation restarted;
        if(!Expect(restarted.restore(state),"mid-cycle state restores")||
           !Expect(restarted.serialize()==state,"serialization round trips exactly")) return 1;
        rotation=restarted;
      }
    }
    if(round>0) {
      int different=0;
      for(int i=0;i<2000;i++) if(selected.at(i)!=previous.at(i)) different++;
      if(!Expect(different>1800,"later rotations get a fresh shuffle")||
         !Expect(selected.first()!=previous.last(),"no immediate boundary repeat")) return 1;
    }
    previous=selected;
  }

  RDSchedRotation a,b;
  QRandomGenerator arng(17),brng(17);
  QHash<unsigned,int> ah,bh;
  for(int i=0;i<50;i++) if(!Expect(Draw(&a,members,&ah,&arng)==Draw(&b,members,&bh,&brng),"seeded runs agree")) return 1;

  RDSchedRotation overlap;
  QHash<unsigned,int> used;
  QList<unsigned> abc; abc << 1 << 2 << 3;
  QList<unsigned> cd; cd << 3 << 4;
  overlap.select("abc",abc,abc,used,&rng);
  overlap.select("cd",cd,cd,used,&rng);
  overlap.consume(3);
  if(!Expect(overlap.select("cd",cd,cd,used,&rng)==4,"overlapping pools share consumption")) return 1;

  RDSchedRotation blocked;
  blocked.select("blocked",abc,abc,used,&rng);
  blocked.consume(1);
  blocked.consume(2);
  used.insert(1,2); used.insert(2,1);
  bool reused=false;
  unsigned fallback=blocked.select("blocked",abc,QList<unsigned>()<<1<<2,used,&rng,&reused);
  if(!Expect(fallback==2&&reused,"blocked pool reuses oldest allowed cart")) return 1;
  blocked.consume(fallback);
  unsigned pending=blocked.select("blocked",abc,QList<unsigned>()<<3,used,&rng,&reused);
  if(!Expect(pending==3&&!reused,"forced reuse does not discard waiting cart")) return 1;
  // Removing the sole waiting member completes the bag rather than stalling it.
  if(!Expect(blocked.select("blocked",QList<unsigned>()<<1<<2,
                            QList<unsigned>()<<1<<2,used,&rng)!=0,
             "removal of last waiting member starts another round")) return 1;
  if(!Expect(blocked.select("blocked",abc,QList<unsigned>()<<3,used,&rng)==3,
             "newly eligible member joins the unfinished bag")) return 1;

  RDSchedRotation::Constraints limits;
  limits.artist_sep=3;
  limits.artists.insert(1,"one");
  limits.artists.insert(2,"two");
  limits.artists.insert(3,"one");
  RDSchedRotation priority;
  QHash<unsigned,int> times;
  unsigned first=priority.select("group",abc,abc,times,&rng,&reused,
                                 &limits);
  if(!Expect(first==1||first==3,"leave space for both songs by one")) {
    return 1;
  }

  // The oldest allowed song would restart the last artist's wait.
  priority.consume(1);
  priority.consume(2);
  times.insert(1,1);
  times.insert(2,2);
  QList<unsigned> allowed;
  allowed << 1 << 2;
  unsigned next=priority.select("group",abc,allowed,times,&rng,&reused,
                                &limits);
  if(!Expect(next==2&&reused,"protect the waiting artist")||
     !Expect(priority.waiting("group")==QList<unsigned>({3}),
             "fallback preserves the waiting song")) {
    return 1;
  }
  limits.artist_sep=0;
  limits.codes[3] << "FAST";
  limits.codes[1] << "LOUD";
  limits.conflicts["FAST"] << "LOUD";
  next=priority.select("group",abc,allowed,times,&rng,&reused,&limits);
  if(!Expect(next==2&&reused,"avoid extending a clock code block")) {
    return 1;
  }
  limits.codes[2] << "LOUD";
  next=priority.select("group",abc,allowed,times,&rng,&reused,&limits);
  if(!Expect(next==1&&reused,"always schedule an allowed fallback")) {
    return 1;
  }
  RDSchedRotation resumed;
  if(!Expect(resumed.restore(priority.serialize()),"restore stalled pool")) {
    return 1;
  }
  QList<unsigned> expanded=abc;
  expanded << 4;
  allowed << 4;
  next=resumed.select("group",expanded,allowed,times,&rng,&reused,&limits);
  if(!Expect(next==4&&!reused,"added song joins the unfinished round")) {
    return 1;
  }
  resumed.consume(next);
  next=resumed.select("group",expanded,expanded,times,&rng,&reused,
                      &limits);
  if(!Expect(next==3&&!reused,"play the waiting song once allowed")) {
    return 1;
  }

  RDSchedRotation bootstrap;
  if(!Expect(bootstrap.select("new",abc,abc,used,&rng)==3,"missing-history songs get initial priority")) return 1;
  if(!Expect(bootstrap.select("empty",QList<unsigned>(),QList<unsigned>(),used,&rng)==0,"empty pool returns no selection")) return 1;
  QList<unsigned> single; single << 9;
  for(int i=0;i<3;i++) {
    if(!Expect(bootstrap.select("single",single,single,used,&rng)==9,"singleton remains schedulable")) return 1;
    bootstrap.consume(9);
  }

  const char *invalid[]={
    "not-json",
    "{\"format_version\":2,\"last_sequence\":0,\"pools\":[]}",
    "{\"format_version\":1.5,\"last_sequence\":0,\"pools\":[]}",
    "{\"format_version\":1,\"last_sequence\":-1,\"pools\":[]}",
    "{\"format_version\":1,\"last_sequence\":0,\"pools\":[{\"key\":\"x\",\"members\":[1,1],\"remaining\":[]}]}",
    "{\"format_version\":1,\"last_sequence\":0,\"pools\":[{\"key\":\"x\",\"members\":[1],\"remaining\":[2]}]}"
  };
  QByteArray unchanged=rotation.serialize();
  for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
    if(!Expect(!rotation.restore(invalid[i]),"malformed/unsupported state rejected")||
       !Expect(rotation.serialize()==unchanged,"invalid state cannot replace valid state")) return 1;
  }
  return 0;
}
