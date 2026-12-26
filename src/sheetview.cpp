// SPDX-License-Identifier: GPL-3.0-or-later

#include "sheetview.h"

#include <algorithm>
#include <memory>

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QLabel>
#include <QProcess>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStandardPaths>
#include <QtConcurrent>

#ifdef Q_OS_UNIX
#  include <sys/resource.h>
#endif

#include "pageimage.h"
#include "sheetfinder.h"
#include "textpage.h"

namespace {
constexpr int kTimeoutMs = 20000;
constexpr qsizetype kMaxOutput = 200'000'000;
constexpr unsigned long kMaxMemory = 1'500'000'000;

// Letzter Treffer: pdfinfo gibt Titel und Autor samt Zeilenumbrüchen aus, die echten Angaben zur Seite stehen dahinter.
QRegularExpressionMatch LastMatch(const QRegularExpression &expression, const QString &text) {
  QRegularExpressionMatch last;
  QRegularExpressionMatchIterator it = expression.globalMatch(text);
  while (it.hasNext()) last = it.next();
  return last;
}

}  // namespace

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
  pool_.setMaxThreadCount(1);

  resize_timer_.setSingleShot(true);
  resize_timer_.setInterval(200);
  connect(&resize_timer_, &QTimer::timeout, this, [this]() {
    if (page_count_ > 0 && viewport()->width() != rendered_width_) Render();
  });

}

SheetView::~SheetView() { Stop(); }

void SheetView::Stop() {

  ++job_;
  pool_.clear();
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
  QProcess *process = process_;
  auto output = std::make_shared<QByteArray>();
  connect(process, &QProcess::errorOccurred, this, [this, program](const QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) return;
    ShowMessage(tr("%1 fehlt. Bitte das Paket poppler-utils installieren.").arg(program));
  });
  connect(process, &QProcess::readyReadStandardOutput, this, [this, process, output]() {
    output->append(process->readAllStandardOutput());
    if (output->size() > kMaxOutput) ShowMessage(tr("Die Seite ist zu groß."));
  });
  connect(process, &QProcess::finished, this, [this, process, output, done](const int code, const QProcess::ExitStatus status) {
    process_ = nullptr;
    process->deleteLater();
    if (status != QProcess::NormalExit || code != 0) {
      ShowMessage(tr("Die PDF-Datei lässt sich nicht lesen."));
      return;
    }
    done(*output);
  });
  // Eine beschädigte oder bösartige Datei darf weder den Rechner lähmen noch ewig laufen.
  QTimer::singleShot(kTimeoutMs, process, [this, process]() {
    if (process == process_) ShowMessage(tr("Das Laden der Seite dauert zu lange."));
  });
#ifdef Q_OS_UNIX
  process->setChildProcessModifier([]() {
    const rlimit memory{kMaxMemory, kMaxMemory};
    setrlimit(RLIMIT_AS, &memory);
    // Greift auch, wenn das Programm vor dem Ende von pdftoppm beendet wird.
    const rlimit cpu{kTimeoutMs / 1000, kTimeoutMs / 1000};
    setrlimit(RLIMIT_CPU, &cpu);
  });
#endif
  process->setStandardErrorFile(QProcess::nullDevice());
  // Im AppImage liegen die Poppler-Programme neben dem eigenen.
  const QString bundled = QStandardPaths::findExecutable(program, {QCoreApplication::applicationDirPath()});
  process->start(bundled.isEmpty() ? program : bundled, arguments, QIODevice::ReadOnly);

}

template<typename T>
void SheetView::Work(const std::function<T()> &job, const std::function<void(const T &)> &done) {

  Stop();
  const int number = job_;
  auto *watcher = new QFutureWatcher<T>(this);
  connect(watcher, &QFutureWatcher<T>::finished, this, [this, watcher, number, done]() {
    watcher->deleteLater();
    if (number == job_ && watcher->future().resultCount() > 0) done(watcher->result());
  });
  watcher->setFuture(QtConcurrent::run(&pool_, job));

}

void SheetView::ShowMessage(const QString &text) {

  Stop();
  files_.clear();
  text_pages_.clear();
  loading_ = false;
  image_ = dark_image_ = QImage();
  page_ = page_count_ = 0;
  label_->setPixmap(QPixmap());
  label_->setText(text);
  Q_EMIT PageChanged(0, 0);

}

void SheetView::Open(const QStringList &files) {

  ShowMessage(tr("Noten werden geladen …"));
  if (files.isEmpty()) return;
  files_ = files;
  if (IsText(files.constFirst())) {
    Work<QStringList>([path = files.constFirst()]() { return ReadTextPages(path); }, [this](const QStringList &pages) {
      if (pages.isEmpty()) {
        ShowMessage(tr("Die Textdatei ist leer, zu groß oder nicht lesbar."));
        return;
      }
      text_pages_ = pages;
      page_count_ = static_cast<int>(pages.count());
      SetPage(1);
    });
    return;
  }
  if (!IsPdf(files.constFirst())) {
    page_count_ = static_cast<int>(files.count());
    SetPage(1);
    return;
  }
  Run(QStringLiteral("pdfinfo"), {files.constFirst()}, [this](const QByteArray &output) {
    static const QRegularExpression kPages(QStringLiteral("^Pages:\\s+(\\d+)"), QRegularExpression::MultilineOption);
    page_count_ = LastMatch(kPages, QString::fromUtf8(output)).captured(1).toInt();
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

  loading_ = true;
  rendered_width_ = std::max(100, viewport()->width());
  const int width = qRound(rendered_width_ * devicePixelRatioF());
  if (IsPdf(files_.constFirst())) {
    RenderPdf(width);
    return;
  }
  if (!text_pages_.isEmpty()) {
    Work<QImage>([pages = text_pages_, page = page_ - 1, width]() { return DrawTextPage(pages, page, width); }, [this](const QImage &image) { Show(image); });
    return;
  }
  Work<QImage>([path = files_.at(page_ - 1), width]() { return ReadPage(path, width); }, [this](const QImage &image) { Show(image); });

}

void SheetView::RenderPdf(const int width) {

  // Erst die Größe der Seite, damit pdftoppm nie mehr zeichnet als erlaubt.
  const QString page = QString::number(page_);
  Run(QStringLiteral("pdfinfo"), {QStringLiteral("-f"), page, QStringLiteral("-l"), page, files_.constFirst()}, [this, page, width](const QByteArray &output) {
    const QString text = QString::fromUtf8(output);
    static const QRegularExpression kSize(QStringLiteral("^Page\\s+\\d+ size:\\s+([\\d.]+) x ([\\d.]+)"), QRegularExpression::MultilineOption);
    static const QRegularExpression kRotation(QStringLiteral("^Page\\s+\\d+ rot:\\s+(\\d+)"), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = LastMatch(kSize, text);
    QSizeF source(match.captured(1).toDouble(), match.captured(2).toDouble());
    if (LastMatch(kRotation, text).captured(1).toInt() % 180 == 90) source.transpose();
    const QSize size = PageSize(source, width);
    if (size.isEmpty()) {
      ShowMessage(tr("Die Seite lässt sich nicht anzeigen."));
      return;
    }
    // -cropbox: die Größe von pdfinfo ist die des sichtbaren Bereichs.
    // -scale-to gilt für die längere Seite, die Angaben für x und y vertauscht pdftoppm bei gedrehten Seiten.
    Run(QStringLiteral("pdftoppm"),
        {QStringLiteral("-png"), QStringLiteral("-cropbox"), QStringLiteral("-f"), page, QStringLiteral("-l"), page, QStringLiteral("-scale-to"), QString::number(std::max(size.width(), size.height())), files_.constFirst()},
        [this, width](const QByteArray &png) { Work<QImage>([png, width]() { return FitPage(QImage::fromData(png, "PNG"), width); }, [this](const QImage &image) { Show(image); }); });
  });

}

void SheetView::Show(const QImage &image) {

  if (image.isNull()) {
    ShowMessage(tr("Die Seite lässt sich nicht anzeigen."));
    return;
  }
  loading_ = false;
  image_ = image;
  image_.setDevicePixelRatio(devicePixelRatioF());
  dark_image_ = QImage();
  place_page_ = true;
  ShowImage();

}

void SheetView::ShowImage() {

  if (dark_ && dark_image_.isNull()) {
    Work<QImage>([image = image_]() { return DarkPage(image); }, [this](const QImage &image) {
      dark_image_ = image.isNull() ? image_ : image;
      dark_image_.setDevicePixelRatio(image_.devicePixelRatio());
      ShowImage();
    });
    return;
  }
  label_->setPixmap(QPixmap::fromImage(dark_ ? dark_image_ : image_));
  if (!place_page_) return;
  place_page_ = false;
  // Die Größe des Bildes gilt erst nach dem nächsten Layout.
  QTimer::singleShot(0, this, [this]() { verticalScrollBar()->setValue(scroll_to_end_ ? verticalScrollBar()->maximum() : 0); });

}

void SheetView::SetDark(const bool dark) {

  if (dark == dark_) return;
  dark_ = dark;
  // Wird gerade eine Seite geladen, erscheint sie gleich in der neuen Fassung.
  if (has_image() && !loading_) ShowImage();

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
