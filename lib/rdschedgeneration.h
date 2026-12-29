// rdschedgeneration.h
//
// Per-service state used while a log is being generated.
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.
//
//   This program is distributed in the hope that it will be useful,
//   but WITHOUT ANY WARRANTY; without even the implied warranty of
//   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//   GNU General Public License for more details.

#ifndef RDSCHEDGENERATION_H
#define RDSCHEDGENERATION_H

#include <QHash>
#include <QDate>
#include <QList>
#include <QMap>
#include <QRandomGenerator>
#include <QSet>
#include <QStringList>

#include "rdschedrotation.h"

class RDSchedulerServiceLock
{
 public:
  RDSchedulerServiceLock(const QString &service_name,QString *err_msg);
  ~RDSchedulerServiceLock();
  bool isLocked() const;
  bool isStillHeld(QString *err_msg) const;
  bool protects(const QString &service_name) const;

 private:
  QString lock_name;
  bool locked;
};

class RDSchedGeneration
{
 public:
  struct Cart {
    unsigned number;
    QString artist;
    QString title;
    QStringList codes;
  };
  struct History {
    unsigned id;
    unsigned cart;
    int stack_id;
    QString artist;
    QString title;
    QStringList codes;
  };
  struct Rule {
    QString code;
    int max_row;
    int min_wait;
    QString not_after;
    QString or_after;
    QString or_after_ii;
    bool not_after_voice_track;
  };
  explicit RDSchedGeneration(const QString &service_name,
                             RDSchedulerServiceLock *service_lock=NULL);
  const QList<Cart> &carts(const QString &group_name);
  const QList<Rule> &rules(const QString &clock_name);
  const QList<History> &history() const;
  // Count selections from the supplied cart group or filtered pool.
  QList<History> separationHistory(const QSet<unsigned> &members,
                                  int window) const;
  bool isReady(QString *err_msg) const;
  int nextStackId() const;
  int nextHistoryPosition() const;
  unsigned selectCart(const QString &pool_key,const QList<unsigned> &members,
                      const QList<unsigned> &eligible,bool *reused,
                      QString *err_msg,
                      const RDSchedRotation::Constraints *limits=NULL);
  QString cartLabel(unsigned number) const;
  QList<unsigned> waiting(const QString &pool_key) const;
  bool record(unsigned cart,const QString &artist,const QString &title,
              const QStringList &codes,QString *err_msg);
  bool canWrite(QString *err_msg) const;
  bool checkpoint(QString *err_msg);
  bool useAirdate(const QDate &date,const QString &logname,
                  const QMap<QDate,QString> &prior_logs,QString *err_msg);
  bool finishAirdate(const QString &published_log,QString *err_msg);
  void ruleBroken();
  void rotationReused();
  void slotUnfilled();
  QString reportTotals() const;
  static bool applyNoReconnect(const QString &sql,QString *err_msg=NULL);
  static unsigned insertNoReconnect(const QString &sql,bool *ok,QString *err_msg=NULL);
  bool cleanupPartialWrite(unsigned log_line_id,unsigned stack_line_id,
                           QString *err_msg) const;
  static void setTestSeed(unsigned seed);
  static void clearTestSeed();
  static bool prepareService(const QString &service_name,
                             RDSchedulerServiceLock *service_lock,QString *err_msg);

 private:
  void loadHistory();
  void loadRotation();
  bool saveRotation(const RDSchedRotation &state,QString *err_msg);
  QString service_name;
  int next_stack_id;
  QList<History> service_history;
  QHash<QString,QList<Cart> > group_carts;
  QHash<QString,QList<Rule> > clock_rules;
  QHash<unsigned,int> last_scheduled;
  RDSchedRotation rotation;
  bool ready;
  QString load_error;
  QRandomGenerator rng;
  RDSchedulerServiceLock *lock;
  QDate airdate;
  QString dated_log;
  QList<unsigned> dated_history_carts;
  QString completed_log;
  unsigned completed_line=0;
  int rule_breaks=0;
  int rotation_reuses=0;
  int unfilled_slots=0;
  static bool test_seed_set;
  static unsigned test_seed;
};

#endif  // RDSCHEDGENERATION_H
