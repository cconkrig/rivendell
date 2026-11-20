// Render the actual editor widget and verify validation without a station.
#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QPlainTextEdit>
#include <QPushButton>
#include <rdtimedpaddialog.h>
#include <cstdio>

int main(int argc,char **argv)
{
  QApplication app(argc,argv);
  if(argc!=2) {
    return 2;
  }
  app.setStyle("Fusion");
  app.setFont(QFont("DejaVu Sans",10));
  const QDir output(QString::fromLocal8Bit(argv[1]));
  RDTimedPadDialog dialog("012345_001",
    "00:00:00=Bob Dylan;Like a Rolling Stone\n"
    "00:06:13=Fleetwood Mac;Dreams\n"
    "00:10:32=Donna Summer;I Feel Love\n",true,7200000);
  dialog.show();
  app.processEvents();
  QDialogButtonBox *buttons=dialog.findChild<QDialogButtonBox *>();
  if(!buttons->button(QDialogButtonBox::Save)->isEnabled() ||
     !dialog.grab().save(output.filePath("timed-pad-editor.png"))) {
    return 1;
  }
  dialog.findChild<QPlainTextEdit *>()->appendPlainText("00:05:00=Artist;Out of order");
  app.processEvents();
  if(buttons->button(QDialogButtonBox::Save)->isEnabled() ||
     !dialog.grab().save(output.filePath("timed-pad-validation.png"))) {
    return 1;
  }
  printf("Timed PAD editor: valid save, invalid save blocked, screenshots passed\n");
  return 0;
}
