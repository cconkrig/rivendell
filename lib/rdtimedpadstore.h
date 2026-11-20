#ifndef RDTIMEDPADSTORE_H
#define RDTIMEDPADSTORE_H
#include "rdtimedpad.h"

class RDTimedPadStore
{
 public:
  static bool load(const QString &cut,QString *text,bool *enabled,
                   QString *error);
  static bool save(const QString &cut,const QString &text,bool enabled,
                   QString *error);
  static bool copy(const QString &source,const QString &destination,
                   QString *error);
  static bool clear(const QString &cut,QString *error);
};
#endif
