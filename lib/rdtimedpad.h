// Timed artist/title metadata, with offsets measured from the audio file start.
#ifndef RDTIMEDPAD_H
#define RDTIMEDPAD_H

#include <QJsonObject>
#include <QString>
#include <QVector>

struct RDTimedPadEntry {
  int offset;
  QString artist;
  QString title;
};

class RDTimedPad
{
 public:
  QVector<RDTimedPadEntry> entries;
  bool parse(const QString &text,QString *error,int length=-1);
  QString text() const;
  int indexAt(int offset) const;
  void appendSection(const RDTimedPad &source,int fileStart,int duration,
                     int outputOffset,const QString &artist,const QString &title);
  // Override only the outgoing PAD object, never the cart or log record.
  QJsonObject apply(QJsonObject pad,int filePosition,int fileEnd,
                    const QString &startDateTime) const;
  static QString timestamp(int offset);
};

#endif
