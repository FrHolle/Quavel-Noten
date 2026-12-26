#pragma once

#include <functional>

#include <QImage>
#include <QScrollArea>
#include <QString>
#include <QStringList>
#include <QTimer>

class QLabel;
class QProcess;

// Zeigt eine Seite in Fensterbreite. PDF-Dateien lesen pdfinfo und pdftoppm (Poppler) in eigenen Prozessen, Bilder liest Qt.
class SheetView : public QScrollArea {
  Q_OBJECT

 public:
  explicit SheetView(QWidget *parent = nullptr);
  ~SheetView() override;

  // Eine PDF-Datei oder ein Bild je Seite
  void Open(const QStringList &files);
  void ShowMessage(const QString &text);
  void SetPage(int page);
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
  void Render();
  void Show(const QImage &image, int width, qreal ratio);

  QLabel *label_;
  QProcess *process_ = nullptr;
  QTimer resize_timer_;
  QStringList files_;
  QImage image_;
  int page_ = 0;
  int page_count_ = 0;
  int rendered_width_ = 0;
  bool scroll_to_end_ = false;
};
