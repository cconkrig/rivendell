#include "rdtimedpad.h"

#include <QRegularExpression>
#include <QStringList>
#include <limits>

namespace {
QString escape(QString value)
{
  return value.replace('\r',' ').replace('\n',' ').replace("\\","\\\\").replace(";","\\;");
}
}

bool RDTimedPad::parse(const QString &text,QString *error,int length)
{
  entries.clear();
  error->clear();
  const QRegularExpression re("^([0-9]{2,}):([0-5][0-9]):([0-5][0-9])(?:\\.([0-9]{3}))?=(.*)$");
  QString input=text;
  if(input.startsWith(QChar(0xfeff))) {
    input.remove(0,1);
  }
  const QStringList lines=input.split('\n');
  QVector<RDTimedPadEntry> parsed;
  for(int n=0;n<lines.size();++n) {
    const QString line=lines[n].trimmed();
    if(line.isEmpty()) {
      continue;
    }
    const QRegularExpressionMatch match=re.match(line);
    QString reason;
    RDTimedPadEntry entry;
    if(!match.hasMatch()) {
      reason="Use HH:MM:SS=Artist;Title.";
    }
    else {
      bool ok=false;
      const qint64 hours=match.captured(1).toLongLong(&ok);
      if(!ok || hours>596) {
        reason="Time is too large.";
      }
      else {
        const qint64 offset=hours*3600000+match.captured(2).toInt()*60000+
          match.captured(3).toInt()*1000+match.captured(4).toInt();
        if(offset>std::numeric_limits<int>::max()) {
          reason="Time is too large.";
        }
        else {
          entry.offset=int(offset);
          QStringList fields;
          QString field;
          bool quoted=false;
          const QString payload=match.captured(5);
          for(const QChar ch:payload) {
            if(quoted) {
              if(ch!=';' && ch!='\\') {
                reason="Use \\; for a semicolon or \\\\ for a backslash.";
                break;
              }
              field+=ch;
              quoted=false;
            }
            else if(ch=='\\') {
              quoted=true;
            }
            else if(ch==';') {
              fields.push_back(field.trimmed());
              field.clear();
            }
            else {
              field+=ch;
            }
          }
          fields.push_back(field.trimmed());
          if(quoted || fields.size()!=2) {
            reason="Separate artist and title with one semicolon. Use \\; within a name.";
          }
          if(reason.isEmpty()) {
            entry.artist=fields[0];
            entry.title=fields[1];
            if(entry.title.isEmpty()) {
              reason="Enter a title.";
            }
            else if(entry.artist.size()>191 || entry.title.size()>191) {
              reason="Artist and title must each be 191 characters or fewer.";
            }
            else if(!parsed.isEmpty() && entry.offset<=parsed.last().offset) {
              reason="Times must be in increasing order, with no duplicates.";
            }
            else if(length>=0 && entry.offset>=length) {
              reason="Time must be before the end of the audio.";
            }
          }
        }
      }
    }
    if(!reason.isEmpty()) {
      *error=QString("Line %1: %2").arg(n+1).arg(reason);
      return false;
    }
    parsed.push_back(entry);
  }
  entries=parsed;
  return true;
}

QString RDTimedPad::timestamp(int offset)
{
  QString ret=QString("%1:%2:%3").arg(offset/3600000,2,10,QChar('0'))
    .arg((offset/60000)%60,2,10,QChar('0'))
    .arg((offset/1000)%60,2,10,QChar('0'));
  if(offset%1000) {
    ret+=QString(".%1").arg(offset%1000,3,10,QChar('0'));
  }
  return ret;
}

QString RDTimedPad::text() const
{
  QString ret;
  for(const RDTimedPadEntry &entry:entries) {
    ret+=timestamp(entry.offset)+"="+escape(entry.artist)+";"+escape(entry.title)+"\n";
  }
  return ret;
}

int RDTimedPad::indexAt(int offset) const
{
  int result=-1;
  for(int i=0;i<entries.size() && entries[i].offset<=offset;++i) {
    result=i;
  }
  return result;
}

void RDTimedPad::appendSection(const RDTimedPad &source,int fileStart,int duration,
                               int outputOffset,const QString &artist,const QString &title)
{
  if(duration<=0) {
    return;
  }
  while(!entries.isEmpty() && entries.last().offset>=outputOffset) {
    entries.removeLast();
  }
  RDTimedPadEntry first={outputOffset,artist,title};
  const int active=source.indexAt(fileStart);
  if(active>=0) {
    first.artist=source.entries[active].artist;
    first.title=source.entries[active].title;
  }
  entries.push_back(first);
  for(const RDTimedPadEntry &entry:source.entries) {
    if(entry.offset>fileStart && entry.offset<fileStart+duration) {
      RDTimedPadEntry next=entry;
      next.offset=outputOffset+entry.offset-fileStart;
      entries.push_back(next);
    }
  }
}

QJsonObject RDTimedPad::apply(QJsonObject pad,int filePosition,int fileEnd,
                             const QString &startDateTime) const
{
  const int index=indexAt(filePosition);
  if(index<0) {
    return pad;
  }
  const RDTimedPadEntry &entry=entries[index];
  // Do not attribute the containing show's album/identifiers to this song.
  const QStringList fields={"album","label","publisher","composer","conductor",
    "songId","isrc","isci","recordingMbId","releaseMbId"};
  for(const QString &field:fields) {
    pad.insert(field,QString());
  }
  pad.insert("year",QJsonValue());
  pad.insert("artist",entry.artist);
  pad.insert("title",entry.title);
  pad.insert("startDateTime",startDateTime);
  const int end=index+1<entries.size()?qMin(fileEnd,entries[index+1].offset):fileEnd;
  pad.insert("length",qMax(0,end-entry.offset));
  return pad;
}
