#include "rdtimedpaddialog.h"
#include "rdtimedpad.h"
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

RDTimedPadDialog::RDTimedPadDialog(const QString &cut,const QString &text,
                                   bool enabled,int length,QWidget *parent)
  : QDialog(parent),pad_length(length)
{
  setWindowTitle(tr("Timed PAD — Cut %1").arg(cut));
  setModal(true);
  resize(720,480);
  setMinimumSize(600,380);
  QVBoxLayout *layout=new QVBoxLayout(this);
  layout->setContentsMargins(16,16,16,16);
  layout->setSpacing(12);
  pad_enabled=new QCheckBox(tr("Use timed PAD for this cut"),this);
  pad_enabled->setChecked(enabled);
  layout->addWidget(pad_enabled);
  QLabel *help=new QLabel(tr("One song per line: HH:MM:SS=Artist;Title\n"
    "Times are measured from the start of the audio file."),this);
  help->setWordWrap(true);
  layout->addWidget(help);
  pad_text=new QPlainTextEdit(this);
  pad_text->setObjectName("timedPadText");
  pad_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  pad_text->setPlaceholderText("00:00:00=Bob Dylan;Like a Rolling Stone\n"
                              "00:06:13=Fleetwood Mac;Dreams");
  pad_text->setPlainText(text);
  layout->addWidget(pad_text,1);
  pad_status=new QLabel(this);
  pad_status->setWordWrap(true);
  pad_status->setObjectName("timedPadStatus");
  layout->addWidget(pad_status);
  QLabel *fallback=new QLabel(tr("Before the first entry, or when disabled, "
                                 "PAD uses the cart/cut information."),this);
  fallback->setWordWrap(true);
  layout->addWidget(fallback);
  QHBoxLayout *buttons=new QHBoxLayout();
  QPushButton *load=new QPushButton(tr("Load Text File…"),this);
  connect(load,SIGNAL(clicked()),this,SLOT(loadFile()));
  buttons->addWidget(load);
  buttons->addStretch();
  pad_buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel,this);
  connect(pad_buttons,SIGNAL(accepted()),this,SLOT(accept()));
  connect(pad_buttons,SIGNAL(rejected()),this,SLOT(reject()));
  buttons->addWidget(pad_buttons);
  layout->addLayout(buttons);
  connect(pad_text,SIGNAL(textChanged()),this,SLOT(validate()));
  connect(pad_enabled,SIGNAL(toggled(bool)),this,SLOT(validate()));
  validate();
}

QString RDTimedPadDialog::padText() const
{
  return pad_text->toPlainText();
}

bool RDTimedPadDialog::padEnabled() const
{
  return pad_enabled->isChecked();
}

void RDTimedPadDialog::validate()
{
  QString error;
  RDTimedPad pad;
  bool valid=pad.parse(padText(),&error,pad_length);
  if(valid && padEnabled() && pad.entries.isEmpty()) {
    valid=false;
    error=tr("Enter at least one song, or turn off timed PAD.");
  }
  pad_status->setText(valid?tr("%1 timed PAD entries").arg(pad.entries.size()):error);
  pad_status->setStyleSheet(valid?QString():"color: #b00020;");
  pad_buttons->button(QDialogButtonBox::Save)->setEnabled(valid);
}

void RDTimedPadDialog::loadFile()
{
  QString filename=QFileDialog::getOpenFileName(this,tr("Load Timed PAD"),QString(),
                                              tr("Text files (*.txt);;All files (*)"));
  if(filename.isEmpty()) {
    return;
  }
  QFile file(filename);
  if(!file.open(QIODevice::ReadOnly) || file.size()>1024*1024) {
    QMessageBox::warning(this,tr("Load Timed PAD"),
                          tr("Unable to read this file. Choose a UTF-8 text file under 1 MB."));
    return;
  }
  pad_text->setPlainText(QString::fromUtf8(file.readAll()));
}
