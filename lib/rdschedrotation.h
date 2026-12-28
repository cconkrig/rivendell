// Persistent scheduler shuffle bags. Licensed under GPL version 2.
#ifndef RDSCHEDROTATION_H
#define RDSCHEDROTATION_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QRandomGenerator>
#include <QSet>
#include <QString>
#include <QStringList>

class RDSchedRotation
{
 public:
  struct Constraints {
    int artist_sep=0;
    int title_sep=0;
    QHash<unsigned,QString> artists;
    QHash<unsigned,QString> titles;
    QHash<unsigned,QStringList> codes;
    QHash<QString,QStringList> conflicts;
  };
  RDSchedRotation();
  unsigned select(const QString &pool_key,const QList<unsigned> &members,
                  const QList<unsigned> &eligible,
                  const QHash<unsigned,int> &last_scheduled,
                  QRandomGenerator *rng,bool *reused=NULL,
                  const Constraints *limits=NULL);
  QList<unsigned> waiting(const QString &pool_key) const;
  void replayPool(const QString &pool_key,const QList<unsigned> &members,
                  const QList<unsigned> &chronological_carts);
  void consume(unsigned cart);
  QByteArray serialize() const;
  bool restore(const QByteArray &data,QString *err_msg=NULL);
  int lastSequence() const;
  void setLastSequence(int sequence);

 private:
  static void Prioritize(QSet<unsigned> *choices,
                         const QSet<unsigned> &pending,
                         const Constraints &limits);
  static void ProtectWaiting(QSet<unsigned> *choices,
                             const QSet<unsigned> &pending,
                             const Constraints &limits);
  struct Pool {
    QSet<unsigned> members;
    QSet<unsigned> remaining;
  };
  QHash<QString,Pool> pools;
  int last_sequence;
};
#endif
