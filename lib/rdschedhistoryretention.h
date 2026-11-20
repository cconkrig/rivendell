// rdschedhistoryretention.h
//
// Select retained scheduler history and perform service-locked maintenance.
//
//   This program is free software; you can redistribute it and/or modify
//   it under the terms of the GNU General Public License version 2 as
//   published by the Free Software Foundation.

#ifndef RDSCHEDHISTORYRETENTION_H
#define RDSCHEDHISTORYRETENTION_H

#include <QList>
#include <QSet>

#include <rdschedgeneration.h>

class RDSchedHistoryRetention
{
 public:
  struct SeparationWindow {
    QSet<unsigned> carts;
    int length;
  };
  // Run the same service-locked maintenance path used by rdmaint.
  static bool purge(QString *err_msg);
  static QSet<unsigned> retainedIds(
    const QList<RDSchedGeneration::History> &rows,
    const QSet<unsigned> &existing_carts,int recent_window,
    const QList<SeparationWindow> &windows=QList<SeparationWindow>());
  static QSet<unsigned> purgeIds(
    const QList<RDSchedGeneration::History> &rows,
    const QSet<unsigned> &existing_carts,int recent_window,
    const QSet<unsigned> &eligible_ids,
    const QList<SeparationWindow> &windows=QList<SeparationWindow>());
};

#endif  // RDSCHEDHISTORYRETENTION_H
