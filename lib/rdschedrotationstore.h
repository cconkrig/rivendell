// rdschedrotationstore.h
//
// Persist scheduler rotation state while the caller holds its service lock.
//
//   (C) Copyright 2026
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License version 2 as
// published by the Free Software Foundation.

#ifndef RDSCHEDROTATIONSTORE_H
#define RDSCHEDROTATIONSTORE_H

#include <QByteArray>
#include <QString>

class RDSchedRotationStore
{
 public:
  static bool createTable(QString *err_msg);
  static bool validateTable(QString *err_msg);
  static bool read(const QString &service_name,QByteArray *state,bool *exists,
                   QString *err_msg);
  static bool write(const QString &service_name,QByteArray state,
                    QString *err_msg);
};

#endif  // RDSCHEDROTATIONSTORE_H
