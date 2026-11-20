#ifndef RDTIMEDPADDIALOG_H
#define RDTIMEDPADDIALOG_H
#include <QDialog>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QLabel>
#include <QDialogButtonBox>

class RDTimedPadDialog : public QDialog
{
  Q_OBJECT
 public:
  RDTimedPadDialog(const QString &cut,const QString &text,bool enabled,
                   int length,QWidget *parent=0);
  QString padText() const;
  bool padEnabled() const;
 private slots:
  void validate();
  void loadFile();
 private:
  QCheckBox *pad_enabled;
  QPlainTextEdit *pad_text;
  QLabel *pad_status;
  QDialogButtonBox *pad_buttons;
  int pad_length;
};
#endif
