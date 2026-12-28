// Persistent scheduler shuffle bags. Licensed under GPL version 2.
#include <algorithm>
#include <climits>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QStringList>

#include "rdschedrotation.h"

namespace {
QSet<unsigned> CartSet(const QList<unsigned> &carts)
{
  QSet<unsigned> result;
  for(int i=0;i<carts.size();i++) if(carts.at(i)>0) result.insert(carts.at(i));
  return result;
}

QJsonArray CartArray(const QSet<unsigned> &carts)
{
  QList<unsigned> sorted=carts.values();
  std::sort(sorted.begin(),sorted.end());
  QJsonArray array;
  for(int i=0;i<sorted.size();i++) array.append(double(sorted.at(i)));
  return array;
}

bool ReadCarts(const QJsonValue &value,QSet<unsigned> *carts)
{
  if(!value.isArray()) return false;
  QJsonArray array=value.toArray();
  for(int i=0;i<array.size();i++) {
    double number=array.at(i).toDouble(-1);
    if(number<1||number>UINT_MAX||number!=double(unsigned(number))||
       carts->contains(unsigned(number))) return false;
    carts->insert(unsigned(number));
  }
  return true;
}
}

RDSchedRotation::RDSchedRotation():last_sequence(0)
{
}

unsigned RDSchedRotation::select(const QString &pool_key,
                                 const QList<unsigned> &members,
                                 const QList<unsigned> &eligible,
                                 const QHash<unsigned,int> &last_scheduled,
                                 QRandomGenerator *rng,bool *reused,
                                 const Constraints *limits)
{
  if(reused!=NULL) *reused=false;
  QSet<unsigned> current=CartSet(members);
  QSet<unsigned> allowed=CartSet(eligible);
  allowed.intersect(current);
  if(pool_key.isEmpty()||allowed.isEmpty()) return 0;

  if(!pools.contains(pool_key)) {
    Pool pool;
    pool.members=current;
    // Use missing-history carts first on adoption of a pool. History cannot
    // recover a prior round, but it can avoid replaying the known recent carts.
    for(QSet<unsigned>::const_iterator it=current.constBegin();it!=current.constEnd();++it) {
      if(!last_scheduled.contains(*it)) pool.remaining.insert(*it);
    }
    if(pool.remaining.isEmpty()) pool.remaining=current;
    pools.insert(pool_key,pool);
  }
  Pool &pool=pools[pool_key];
  QSet<unsigned> additions=current;
  additions.subtract(pool.members);
  pool.remaining.intersect(current);
  pool.remaining.unite(additions);
  pool.members=current;
  // This also handles removal of the final waiting cart from the library.
  if(pool.remaining.isEmpty()) pool.remaining=current;

  QSet<unsigned> choices=allowed;
  choices.intersect(pool.remaining);
  if(choices.isEmpty()) {
    // Do not reset an unfinished bag just because its remaining members are
    // temporarily blocked by artist/title/code rules. Reuse the oldest allowed
    // cart, report it, and keep waiting for those unplayed members.
    if(reused!=NULL) *reused=true;
    if(limits!=NULL) {
      ProtectWaiting(&allowed,pool.remaining,*limits);
    }
    int oldest=INT_MAX;
    for(QSet<unsigned>::const_iterator it=allowed.constBegin();it!=allowed.constEnd();++it) {
      int age=last_scheduled.value(*it,-1);
      if(age<oldest) { oldest=age; choices.clear(); }
      if(age==oldest) choices.insert(*it);
    }
  }
  else {
    if(limits!=NULL) {
      Prioritize(&choices,pool.remaining,*limits);
    }
    QSet<unsigned> unknown;
    for(QSet<unsigned>::const_iterator it=choices.constBegin();it!=choices.constEnd();++it) {
      if(!last_scheduled.contains(*it)) unknown.insert(*it);
    }
    if(!unknown.isEmpty()) choices=unknown;
    // A fresh permutation may otherwise repeat the previous round's final
    // song immediately. Existing separation rules handle longer intervals.
    if(choices.size()>1) {
      unsigned recent_cart=0;
      int recent_sequence=-1;
      for(QHash<unsigned,int>::const_iterator it=last_scheduled.constBegin();it!=last_scheduled.constEnd();++it) {
        if(it.value()>recent_sequence) { recent_sequence=it.value(); recent_cart=it.key(); }
      }
      choices.remove(recent_cart);
    }
  }
  QList<unsigned> ordered=choices.values();
  std::sort(ordered.begin(),ordered.end());
  return ordered.at(rng->bounded(ordered.size()));
}

QList<unsigned> RDSchedRotation::waiting(const QString &pool_key) const
{
  QList<unsigned> carts=pools.value(pool_key).remaining.values();
  std::sort(carts.begin(),carts.end());
  return carts;
}


void RDSchedRotation::replayPool(const QString &pool_key,
                                const QList<unsigned> &members,
                                const QList<unsigned> &chronological_carts)
{
  if(pools.contains(pool_key)||members.isEmpty()) {
    return;
  }
  Pool pool;
  pool.members=CartSet(members);
  for(unsigned cart : chronological_carts) {
    if(pool.members.contains(cart)) {
      if(pool.remaining.isEmpty()) {
        pool.remaining=pool.members;
      }
      pool.remaining.remove(cart);
    }
  }
  pools.insert(pool_key,pool);
}


void RDSchedRotation::Prioritize(QSet<unsigned> *choices,
                                 const QSet<unsigned> &pending,
                                 const Constraints &limits)
{
  if(limits.artist_sep<=0||choices->size()<2) {
    return;
  }
  QHash<QString,int> counts;
  for(unsigned cart : pending) {
    counts[limits.artists.value(cart)]++;
  }

  // Leave room for the gaps between songs by the same artist. Start
  // giving priority when half the remaining draws are needed for them.
  int highest=1;
  QSet<unsigned> urgent;
  for(unsigned cart : *choices) {
    int count=counts.value(limits.artists.value(cart));
    if(count>1&&count>=highest&&
       2*(count-1)*(limits.artist_sep+1)>=pending.size()-1) {
      if(count>highest) {
        highest=count;
        urgent.clear();
      }
      urgent.insert(cart);
    }
  }
  if(!urgent.isEmpty()) {
    *choices=urgent;
  }
}


void RDSchedRotation::ProtectWaiting(QSet<unsigned> *choices,
                                     const QSet<unsigned> &pending,
                                     const Constraints &limits)
{
  // A fallback can start a new wait even when the blocked song is only
  // one selection away. Prefer a draw that leaves its countdown alone.
  QSet<QString> artists;
  QSet<QPair<QString,QString> > songs;
  QSet<QString> codes;
  for(unsigned cart : pending) {
    QString artist=limits.artists.value(cart);
    artists.insert(artist);
    songs.insert(qMakePair(artist,limits.titles.value(cart)));
    for(const QString &code : limits.codes.value(cart)) {
      for(const QString &conflict : limits.conflicts.value(code)) {
        codes.insert(conflict);
      }
    }
  }
  QSet<unsigned> safe;
  for(unsigned cart : *choices) {
    QString artist=limits.artists.value(cart);
    if((limits.artist_sep>0&&artists.contains(artist))||
       (limits.title_sep>0&&
        songs.contains(qMakePair(artist,limits.titles.value(cart))))) {
      continue;
    }
    bool conflict=false;
    for(const QString &code : limits.codes.value(cart)) {
      if(codes.contains(code)) {
        conflict=true;
        break;
      }
    }
    if(!conflict) {
      safe.insert(cart);
    }
  }
  if(!safe.isEmpty()) {
    *choices=safe;
  }
}


void RDSchedRotation::consume(unsigned cart)
{
  for(QHash<QString,Pool>::iterator it=pools.begin();it!=pools.end();++it) {
    it->remaining.remove(cart);
  }
}

QByteArray RDSchedRotation::serialize() const
{
  QJsonArray entries;
  QStringList keys=pools.keys();
  keys.sort();
  for(int i=0;i<keys.size();i++) {
    const Pool &pool=pools[keys.at(i)];
    QJsonObject entry;
    entry.insert("key",keys.at(i));
    entry.insert("members",CartArray(pool.members));
    entry.insert("remaining",CartArray(pool.remaining));
    entries.append(entry);
  }
  QJsonObject state;
  state.insert("format_version",1);
  state.insert("last_sequence",last_sequence);
  state.insert("pools",entries);
  return QJsonDocument(state).toJson(QJsonDocument::Compact);
}

bool RDSchedRotation::restore(const QByteArray &data,QString *err_msg)
{
  if(err_msg!=NULL) *err_msg="Invalid scheduler shuffle state; refusing to reset the rotation";
  QJsonParseError error;
  QJsonDocument document=QJsonDocument::fromJson(data,&error);
  if(error.error!=QJsonParseError::NoError||!document.isObject()) return false;
  QJsonObject state=document.object();
  if(state.value("format_version").toDouble(-1)!=1||
     !state.value("pools").isArray()) return false;
  double sequence=state.value("last_sequence").toDouble(-1);
  if(sequence<0||sequence>INT_MAX||sequence!=double(int(sequence))) return false;
  QHash<QString,Pool> restored;
  QJsonArray entries=state.value("pools").toArray();
  for(int i=0;i<entries.size();i++) {
    if(!entries.at(i).isObject()) return false;
    QJsonObject entry=entries.at(i).toObject();
    QString key=entry.value("key").toString();
    Pool pool;
    if(key.isEmpty()||restored.contains(key)||
       !ReadCarts(entry.value("members"),&pool.members)||pool.members.isEmpty()||
       !ReadCarts(entry.value("remaining"),&pool.remaining)) return false;
    QSet<unsigned> outside=pool.remaining;
    outside.subtract(pool.members);
    if(!outside.isEmpty()) return false;
    restored.insert(key,pool);
  }
  pools=restored;
  last_sequence=int(sequence);
  if(err_msg!=NULL) err_msg->clear();
  return true;
}

int RDSchedRotation::lastSequence() const { return last_sequence; }
void RDSchedRotation::setLastSequence(int sequence) { last_sequence=sequence; }
