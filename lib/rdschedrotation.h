// Persistent scheduler shuffle bags. Licensed under GPL version 2.
#ifndef RDSCHEDROTATION_H
#define RDSCHEDROTATION_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QRandomGenerator>
#include <QSet>
#include <QString>

class RDSchedRotation
{
 public:
  RDSchedRotation();
  unsigned select(const QString &pool_key,const QList<unsigned> &members,
                  const QList<unsigned> &eligible,
                  const QHash<unsigned,int> &last_scheduled,
                  QRandomGenerator *rng,bool *reused=NULL);
  void consume(unsigned cart);
  QByteArray serialize() const;
  bool restore(const QByteArray &data,QString *err_msg=NULL);
  int lastSequence() const;
  void setLastSequence(int sequence);

 private:
  struct Pool {
    QSet<unsigned> members;
    QSet<unsigned> remaining;
  };
  QHash<QString,Pool> pools;
  int last_sequence;
};
#endif
