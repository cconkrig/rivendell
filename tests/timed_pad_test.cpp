// Standalone regression tests: no station, audio server, or database required.
#include <QCoreApplication>
#include <QJsonObject>
#include <cstdio>
#include <cstdlib>
#include <rdtimedpad.h>

static int checks=0;
static void require(bool condition,const char *message)
{
  ++checks;
  if(!condition) {
    fprintf(stderr,"FAIL: %s\n",message);
    exit(1);
  }
}

int main(int argc,char **argv)
{
  QCoreApplication app(argc,argv);
  RDTimedPad pad;
  QString error;
  const QString sample="00:00:00=Bob Dylan;Like a Rolling Stone\r\n"
    "00:06:13=Fleetwood Mac;Dreams\n00:10:32.125=Donna Summer;I Feel Love\n";
  require(pad.parse(sample,&error,1200000),"user format and CRLF");
  require(pad.entries.size()==3,"all songs parsed");
  require(pad.indexAt(-1)==-1,"before first cue uses cart data");
  require(pad.indexAt(372999)==0,"before boundary");
  require(pad.indexAt(373000)==1,"at boundary");
  require(pad.indexAt(632124)==1,"millisecond boundary before");
  require(pad.indexAt(632125)==2,"millisecond boundary exact");
  require(pad.indexAt(800000)==2,"start partway selects current song");
  require(pad.indexAt(1000)==0,"backward seek selects earlier song");
  RDTimedPad roundtrip;
  require(roundtrip.parse(pad.text(),&error),"exported text imports");
  require(roundtrip.text()==pad.text(),"canonical round trip");
  require(roundtrip.parse("00:00:00=Björk\\; Live;Mix \\; One \\\\ Two=Three",&error),
          "Unicode, escaped semicolon/backslash and equals");
  require(roundtrip.entries[0].artist=="Björk; Live","escaped artist delimiter");
  RDTimedPad again;
  require(again.parse(roundtrip.text(),&error) && again.text()==roundtrip.text(),
          "escaped values round trip");
  require(roundtrip.parse(QString(QChar(0xfeff))+sample,&error),"UTF-8 BOM");
  for(const QString &bad:QStringList{
      "00:60:00=A;B", "00:00:00 A;B", "00:00:00=A;B;C", "00:00:00=A;",
      "00:00:01=A;B\n00:00:01=C;D", "00:00:02=A;B\n00:00:01=C;D",
      "999999999999999:00:00=A;B", "00:00:00=A;B\\"}) {
    require(!roundtrip.parse(bad,&error),"reject malformed input");
    require(error.startsWith("Line "),"error identifies source line");
    require(roundtrip.entries.isEmpty(),"invalid list has no partial entries");
  }
  require(!roundtrip.parse("00:10:00=A;B",&error,600000),"cue at cut end rejected");
  require(roundtrip.parse("00:00:01=;Station ID",&error),"blank artist for non-song content");
  require(roundtrip.parse("\n\n",&error) && roundtrip.entries.isEmpty(),"empty list");
  QJsonObject original{{"cartNumber",12345},{"cutNumber",1},{"title","Mix Show"},
    {"artist","Host"},{"album","Wrong Album"},{"songId","Wrong ID"},{"length",1200000}};
  QJsonObject cue=pad.apply(original,400000,1200000,"2026-10-25T22:06:13-04:00");
  require(cue["artist"]=="Fleetwood Mac" && cue["title"]=="Dreams","PAD artist/title override");
  require(cue["length"].toInt()==259125,"segment length rather than show length");
  require(cue["album"]=="" && cue["songId"]=="","no stale song identifiers");
  require(cue["startDateTime"]=="2026-10-25T22:06:13-04:00","distinct song start time");
  require(cue["cartNumber"].toInt()==12345 && cue["cutNumber"].toInt()==1,"container identity preserved");
  require(original["title"]=="Mix Show","cart metadata remains unchanged");
  require(pad.apply(original,-1,1200000,"")==original,"fallback before first entry");
  require(pad.apply(original,900000,1000000,"")["length"].toInt()==367875,
          "last segment clipped to playback end");
  RDTimedPad rendered;
  rendered.appendSection(pad,400000,300000,0,"Host","Show");
  require(rendered.entries.size()==2 && rendered.entries[0].title=="Dreams",
          "render selected interval starts with active nested song");
  require(rendered.entries[1].offset==232125,"nested cue rebased into output");
  RDTimedPad empty;
  rendered.appendSection(empty,0,90000,300000,"Next Artist","Next Song");
  require(rendered.entries.last().offset==300000,"next audio starts at rendered position");
  rendered.appendSection(empty,0,0,390000,"Skipped","Skipped");
  require(rendered.entries.size()==3,"zero-length and skipped audio adds no PAD");
  require(roundtrip.parse(rendered.text(),&error,390000),"rendered playlist reimports");
  printf("timed_pad_test: %d checks passed\n",checks);
  return 0;
}
