// Native RDLibrary and RDLogEdit screenshots using a disposable database.
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QTimer>
#include <rdapplication.h>
#include <rdconfig.h>
#include "../rdlibrary/edit_cart.h"
#include "../rdlogedit/render_dialog.h"

RDAudioPort *rdaudioport_conf=NULL;
DiskGauge *disk_gauge=NULL;
RDCut *cut_clipboard=NULL;
bool audio_changed=false;

int main(int argc,char **argv)
{
  QApplication app(argc,argv);
  if(argc!=2) {
    return 2;
  }
  const char *database=getenv("RD_TEST_DATABASE");
  RDConfig config;
  config.load();
  if(!database || !QString::fromUtf8(database).startsWith("rivendell_test_") ||
     config.mysqlDbname()!=QString::fromUtf8(database)) {
    return 77;
  }
  app.setStyle("Fusion");
  app.setFont(QFont("DejaVu Sans",10));
  QString error;
  rda=new RDApplication("Timed PAD Screens","timed_pad_screens","",false,NULL);
  if(!rda->open(&error,NULL,false,false)) {
    fprintf(stderr,"%s\n",error.toUtf8().constData());
    return 1;
  }
  rda->user()->setName("user");
  rdaudioport_conf=new RDAudioPort(rda->config()->stationName(),0);
  const QDir output(QString::fromLocal8Bit(argv[1]));
  QString importPath=output.path();
  EditCart cart(QList<unsigned>()<<12345,&importPath,false,false);
  cart.show();
  app.processEvents();
  if(!cart.grab().save(output.filePath("timed-pad-cart.png"))) {
    return 1;
  }
  cart.hide();
  RDLogModel model;
  RenderDialog render;
  bool saved=false;
  QTimer::singleShot(0,[&]() {
    QComboBox *destination=render.findChild<QComboBox *>("renderDestination");
    destination->setCurrentIndex(1);
    QMetaObject::invokeMethod(&render,"toChangedData",Qt::DirectConnection,Q_ARG(int,1));
    render.findChild<QLineEdit *>("renderFilename")->setText("/shows/Saturday Night Mix.wav");
    app.processEvents();
    saved=render.grab().save(output.filePath("timed-pad-render-file.png"));
    render.reject();
  });
  render.exec(rda->user(),&model,0,0);
  if(!saved) {
    return 1;
  }
  QTimer::singleShot(0,[&]() {
    render.findChild<QComboBox *>("renderDestination")->setCurrentIndex(0);
    QMetaObject::invokeMethod(&render,"toChangedData",Qt::DirectConnection,Q_ARG(int,0));
    render.findChild<QLineEdit *>("renderFilename")->setText("012345:001");
    app.processEvents();
    saved=render.grab().save(output.filePath("timed-pad-render-cut.png"));
    render.reject();
  });
  render.exec(rda->user(),&model,0,0);
  return saved?0:1;
}
