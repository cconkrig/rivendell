#ifndef RDTIMEDPADSTORE_H
#define RDTIMEDPADSTORE_H
#include "rdtimedpad.h"

class RDTimedPadStore
{
 public:
  static bool load(const QString &cut,QString *text,bool *enabled,QString *error);
  static bool save(const QString &cut,const QString &text,bool enabled,QString *error);
};
#endif
