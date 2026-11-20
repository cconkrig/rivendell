// Drive the real file chooser before using it in the long service test.
#include <QApplication>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <rdtimedpaddialog.h>
#include <cstdio>

int main(int argc,char **argv)
{
  QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QApplication app(argc,argv);
  if(argc!=2) return 2;
  const QString path=QString::fromLocal8Bit(argv[1]);
  QFile source(path);
  if(!source.open(QIODevice::ReadOnly)) return 1;
  const QString expected=QString::fromUtf8(source.readAll());
  RDTimedPadDialog dialog("810002_001",QString(),false,5400000);
  QTimer poll;
  int attempts=0;
  QObject::connect(&poll,&QTimer::timeout,[&]() {
    if(++attempts>20) {
      fprintf(stderr,"File chooser timed out\n");
      exit(1);
    }
    QFileDialog *chooser=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
    if(!chooser) return;
    QLineEdit *name=chooser->findChild<QLineEdit *>("fileNameEdit");
    QDialogButtonBox *buttons=chooser->findChild<QDialogButtonBox *>();
    if(!name || !buttons) exit(1);
    name->setText(path);
    fprintf(stderr,"Opening %s\n",chooser->selectedFiles().join("|").toUtf8().constData());
    buttons->button(QDialogButtonBox::Open)->click();
  });
  poll.start(250);
  if(!QMetaObject::invokeMethod(&dialog,"loadFile",Qt::DirectConnection)) return 1;
  poll.stop();
  if(dialog.padText()!=expected) return 1;
  printf("Actual Load Text File chooser: exact contents loaded\n");
  return 0;
}
