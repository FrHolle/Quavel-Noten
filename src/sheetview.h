// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <functional>

#include <QImage>
#include <QScrollArea>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

class QLabel;
class QProcess;

// Zeigt eine Seite in Fensterbreite. PDF-Dateien lesen pdfinfo und pdftoppm (Poppler) in eigenen, begrenzten Prozessen.
// Bilder werden in einem eigenen Thread gelesen und umgerechnet.
class SheetView : public QScrollArea {
  Q_OBJECT

 public:
  explicit SheetView(QWidget *parent = nullptr);
  ~SheetView() override;

  // Eine PDF- oder Textdatei oder ein Bild je Seite
  void Open(const QStringList &files);
  void ShowMessage(const QString &text);
  void SetPage(int page);
  // Dunkle Notenblätter, nur in der Anzeige. Die Stelle auf der Seite bleibt.
  void SetDark(bool dark);
  // Blättert erst innerhalb der Seite und danach zur nächsten oder vorigen Seite.
  void Forward();
  void Back();

  int page() const { return page_; }
  int page_count() const { return page_count_; }
  QStringList files() const { return files_; }
  bool has_image() const { return !image_.isNull(); }

 Q_SIGNALS:
  void PageChanged(int page, int count);

 protected:
  void resizeEvent(QResizeEvent *e) override;

 private:
  void Stop();
  void Run(const QString &program, const QStringList &arguments, const std::function<void(const QByteArray &)> &done);
  // Rechnet im eigenen Thread. Ein neuer Auftrag oder Stop() verwirft das Ergebnis.
  template<typename T>
  void Work(const std::function<T()> &job, const std::function<void(const T &)> &done);
  void Render();
  void RenderPdf(int width);
  void Show(const QImage &image);
  void ShowImage();

  QLabel *label_;
  QProcess *process_ = nullptr;
  QThreadPool pool_;
  int job_ = 0;
  QTimer resize_timer_;
  QStringList files_;
  QStringList text_pages_;
  QImage image_;
  QImage dark_image_;
  bool dark_ = false;
  bool loading_ = false;  // Eine Seite wird gelesen, image_ zeigt noch die vorige
  int page_ = 0;
  int page_count_ = 0;
  int rendered_width_ = 0;
  bool scroll_to_end_ = false;
  bool place_page_ = false;  // Neue Seite, die noch an den Anfang oder das Ende gerollt wird
};
