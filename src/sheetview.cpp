#include "sheetview.h"

#include <algorithm>

#include <QCoreApplication>
#include <QImageReader>
#include <QLabel>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStandardPaths>

#include "sheetfinder.h"

SheetView::SheetView(QWidget *parent) : QScrollArea(parent), label_(new QLabel(this)) {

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

SheetView::~SheetView() { Stop(); }

void SheetView::Stop() {

  if (!process_) return;
  process_->disconnect(this);
  process_->kill();
  process_->waitForFinished(1000);
  process_->deleteLater();
  process_ = nullptr;

}

void SheetView::Run(const QString &program, const QStringList &arguments, const std::function<void(const QByteArray &)> &done) {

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
  // Im AppImage liegen die Poppler-Programme neben dem eigenen.
  const QString bundled = QStandardPaths::findExecutable(program, {QCoreApplication::applicationDirPath()});
  process_->start(bundled.isEmpty() ? program : bundled, arguments, QIODevice::ReadOnly);

}

void SheetView::ShowMessage(const QString &text) {

  Stop();
  files_.clear();
  image_ = QImage();
  page_ = page_count_ = 0;
  label_->setPixmap(QPixmap());
  label_->setText(text);
  Q_EMIT PageChanged(0, 0);

}

void SheetView::Open(const QStringList &files) {

  ShowMessage(tr("Noten werden geladen …"));
  if (files.isEmpty()) return;
  files_ = files;
  if (!IsPdf(files.constFirst())) {
    page_count_ = static_cast<int>(files.count());
    SetPage(1);
    return;
  }
  Run(QStringLiteral("pdfinfo"), {files.constFirst()}, [this](const QByteArray &output) {
    static const QRegularExpression kPages(QStringLiteral("^Pages:\\s+(\\d+)"), QRegularExpression::MultilineOption);
    page_count_ = kPages.match(QString::fromUtf8(output)).captured(1).toInt();
    if (page_count_ < 1) {
      ShowMessage(tr("Die PDF-Datei enthält keine Seiten."));
      return;
    }
    SetPage(1);
  });

}

void SheetView::SetPage(const int page) {

  if (page < 1 || page > page_count_ || page == page_) return;
  page_ = page;
  scroll_to_end_ = false;
  Q_EMIT PageChanged(page_, page_count_);
  Render();

}

void SheetView::Render() {

  const int width = std::max(100, viewport()->width());
  rendered_width_ = width;
  const qreal ratio = devicePixelRatioF();
  if (!IsPdf(files_.constFirst())) {
    Stop();
    QImageReader reader(files_.at(page_ - 1));
    // Handyfotos sind oft nur über die Exif-Angabe gedreht.
    reader.setAutoTransform(true);
    Show(reader.read(), width, ratio);
    return;
  }
  const QString page = QString::number(page_);
  Run(QStringLiteral("pdftoppm"),
      {QStringLiteral("-png"), QStringLiteral("-f"), page, QStringLiteral("-l"), page, QStringLiteral("-scale-to-x"), QString::number(qRound(width * ratio)), QStringLiteral("-scale-to-y"), QStringLiteral("-1"), files_.constFirst()},
      [this, width, ratio](const QByteArray &output) { Show(QImage::fromData(output, "PNG"), width, ratio); });

}

void SheetView::Show(const QImage &image, const int width, const qreal ratio) {

  if (image.isNull()) {
    ShowMessage(tr("Die Seite lässt sich nicht anzeigen."));
    return;
  }
  const int pixels = qRound(width * ratio);
  const QImage scaled = image.width() == pixels ? image : image.scaledToWidth(pixels, Qt::SmoothTransformation);
  // Exportierte Noten haben oft einen durchsichtigen Hintergrund, der auf dunklen Oberflächen unlesbar wäre.
  image_ = QImage(scaled.size(), QImage::Format_RGB32);
  image_.fill(Qt::white);
  QPainter(&image_).drawImage(0, 0, scaled);
  image_.setDevicePixelRatio(ratio);
  label_->setPixmap(QPixmap::fromImage(image_));
  // Die Größe des Bildes gilt erst nach dem nächsten Layout.
  QTimer::singleShot(0, this, [this]() { verticalScrollBar()->setValue(scroll_to_end_ ? verticalScrollBar()->maximum() : 0); });

}

void SheetView::Forward() {

  QScrollBar *bar = verticalScrollBar();
  if (bar->value() < bar->maximum()) bar->setValue(bar->value() + bar->pageStep() * 9 / 10);
  else SetPage(page_ + 1);

}

void SheetView::Back() {

  QScrollBar *bar = verticalScrollBar();
  if (bar->value() > bar->minimum()) {
    bar->setValue(bar->value() - bar->pageStep() * 9 / 10);
  }
  else if (page_ > 1) {
    SetPage(page_ - 1);
    scroll_to_end_ = true;  // Gilt, sobald die Seite angezeigt wird
  }

}

void SheetView::resizeEvent(QResizeEvent *e) {

  QScrollArea::resizeEvent(e);
  resize_timer_.start();

}
