#include "pdfview.h"

#include <algorithm>

#include <QLabel>
#include <QProcess>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>

PdfView::PdfView(QWidget *parent) : QScrollArea(parent), label_(new QLabel(this)) {

  label_->setAlignment(Qt::AlignCenter);
  label_->setWordWrap(true);
  label_->setTextFormat(Qt::PlainText);
  setWidget(label_);
  setWidgetResizable(true);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // Immer sichtbar, sonst ändert die Leiste die Breite und löst erneutes Zeichnen aus.
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
  setFocusPolicy(Qt::NoFocus);

  resize_timer_.setSingleShot(true);
  resize_timer_.setInterval(200);
  connect(&resize_timer_, &QTimer::timeout, this, [this]() {
    if (page_count_ > 0 && viewport()->width() != rendered_width_) Render();
  });

}

PdfView::~PdfView() { Stop(); }

void PdfView::Stop() {

  if (!process_) return;
  process_->disconnect(this);
  process_->kill();
  process_->waitForFinished(1000);
  process_->deleteLater();
  process_ = nullptr;

}

void PdfView::Run(const QString &program, const QStringList &arguments, const std::function<void(const QByteArray &)> &done) {

  Stop();
  process_ = new QProcess(this);
  connect(process_, &QProcess::errorOccurred, this, [this, program](const QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) return;
    ShowMessage(tr("%1 fehlt. Bitte das Paket poppler-utils installieren.").arg(program));
  });
  connect(process_, &QProcess::finished, this, [this, done](const int code, const QProcess::ExitStatus status) {
    QProcess *process = process_;
    process_ = nullptr;
    process->deleteLater();
    if (status != QProcess::NormalExit || code != 0) {
      ShowMessage(tr("Die PDF-Datei lässt sich nicht lesen."));
      return;
    }
    done(process->readAllStandardOutput());
  });
  process_->start(program, arguments, QIODevice::ReadOnly);

}

void PdfView::ShowMessage(const QString &text) {

  Stop();
  path_.clear();
  image_ = QImage();
  page_ = page_count_ = 0;
  label_->setPixmap(QPixmap());
  label_->setText(text);
  Q_EMIT PageChanged(0, 0);

}

void PdfView::Open(const QString &path) {

  ShowMessage(tr("Noten werden geladen …"));
  path_ = path;
  Run(QStringLiteral("pdfinfo"), {path}, [this](const QByteArray &output) {
    static const QRegularExpression kPages(QStringLiteral("^Pages:\\s+(\\d+)"), QRegularExpression::MultilineOption);
    page_count_ = kPages.match(QString::fromUtf8(output)).captured(1).toInt();
    if (page_count_ < 1) {
      ShowMessage(tr("Die PDF-Datei enthält keine Seiten."));
      return;
    }
    SetPage(1);
  });

}

void PdfView::SetPage(const int page) {

  if (page < 1 || page > page_count_ || page == page_) return;
  page_ = page;
  scroll_to_end_ = false;
  Q_EMIT PageChanged(page_, page_count_);
  Render();

}

void PdfView::Render() {

  const int width = std::max(100, viewport()->width());
  rendered_width_ = width;
  const qreal ratio = devicePixelRatioF();
  const QString page = QString::number(page_);
  Run(QStringLiteral("pdftoppm"),
      {QStringLiteral("-png"), QStringLiteral("-f"), page, QStringLiteral("-l"), page, QStringLiteral("-scale-to-x"), QString::number(qRound(width * ratio)), QStringLiteral("-scale-to-y"), QStringLiteral("-1"), path_},
      [this, ratio](const QByteArray &output) {
        if (!image_.loadFromData(output, "PNG")) {
          ShowMessage(tr("Die Seite lässt sich nicht anzeigen."));
          return;
        }
        image_.setDevicePixelRatio(ratio);
        label_->setPixmap(QPixmap::fromImage(image_));
        // Die Größe des Bildes gilt erst nach dem nächsten Layout.
        QTimer::singleShot(0, this, [this]() { verticalScrollBar()->setValue(scroll_to_end_ ? verticalScrollBar()->maximum() : 0); });
      });

}

void PdfView::Forward() {

  QScrollBar *bar = verticalScrollBar();
  if (bar->value() < bar->maximum()) bar->setValue(bar->value() + bar->pageStep() * 9 / 10);
  else SetPage(page_ + 1);

}

void PdfView::Back() {

  QScrollBar *bar = verticalScrollBar();
  if (bar->value() > bar->minimum()) {
    bar->setValue(bar->value() - bar->pageStep() * 9 / 10);
  }
  else if (page_ > 1) {
    SetPage(page_ - 1);
    scroll_to_end_ = true;
  }

}

void PdfView::resizeEvent(QResizeEvent *e) {

  QScrollArea::resizeEvent(e);
  resize_timer_.start();

}
