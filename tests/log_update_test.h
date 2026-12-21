// log_update_test.h
// Local log selector, segue and WAVE metadata regressions.

#ifndef LOG_UPDATE_TEST_H
#define LOG_UPDATE_TEST_H

#include <QString>

class LogUpdateTest
{
 public:
  int run();

 private:
  bool CheckSelector();
  bool CheckSegues();
  bool CheckWave(const QString &title);
};

#endif  // LOG_UPDATE_TEST_H
