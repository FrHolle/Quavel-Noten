// SPDX-License-Identifier: GPL-3.0-or-later

#include "pageimage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>

QSize PageSize(const QSizeF &source, const int width) {

  // Auch NaN fällt hier durch.
  if (!(source.width() > 0 && source.height() > 0) || !std::isfinite(source.width()) || !std::isfinite(source.height()) || width < 1) return QSize();
  const double ratio = source.height() / source.width();
  double target = width;
  target = std::min(target, kMaxPageHeight / ratio);
  target = std::min(target, std::sqrt(static_cast<double>(kMaxPagePixels) / ratio));
  return QSize(std::max(1, static_cast<int>(target)), std::clamp(static_cast<int>(target * ratio), 1, kMaxPageHeight));

}

QByteArray ImageFormat(const QByteArray &start) {

  if (start.startsWith("\x89PNG\r\n\x1a\n")) return "png";
  if (start.startsWith("\xff\xd8\xff")) return "jpeg";
  if (start.startsWith("GIF87a") || start.startsWith("GIF89a")) return "gif";
  if (start.startsWith("BM")) return "bmp";
  if (start.startsWith("RIFF") && start.mid(8, 4) == "WEBP") return "webp";
  if (start.startsWith(QByteArray("II*\0", 4)) || start.startsWith(QByteArray("MM\0*", 4))) return "tiff";
  return QByteArray();

}

QImage ReadPage(const QString &path, const int width) {

  // Nur gewöhnliche Dateien
  if (!QFileInfo(path).isFile()) return QImage();
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return QImage();
  const QByteArray format = ImageFormat(file.peek(12));
  if (format.isEmpty()) return QImage();
  QImageReader reader(&file, format);
  reader.setAutoDetectImageFormat(false);
  // Handyfotos sind oft nur über die Exif-Angabe gedreht.
  reader.setAutoTransform(true);
  // Qt liest höchstens 256 MB entpackte Bilddaten.
  return FitPage(reader.read(), width);

}

QImage FitPage(const QImage &image, const int width) {

  if (image.isNull()) return QImage();
  const QSize size = PageSize(image.size(), width);
  if (size.isEmpty()) return QImage();
  QImage page(size, QImage::Format_RGB32);
  if (page.isNull()) return QImage();
  page.fill(Qt::white);
  QPainter(&page).drawImage(0, 0, image.size() == size ? image : image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
  return page;

}

namespace {

constexpr float kPaper = 0.118F;  // #1e1e1e
constexpr float kInk = 0.95F;
constexpr int kCells = 32;  // Raster für die Helligkeit des Papiers, je Richtung

float Luma(const float r, const float g, const float b) { return 0.299F * r + 0.587F * g + 0.114F * b; }

float Luma(const QRgb pixel) { return Luma(qRed(pixel), qGreen(pixel), qBlue(pixel)) / 255.0F; }

// Helligkeit, über der nur noch der angegebene Anteil der Punkte liegt.
float Percentile(const std::array<int, 256> &histogram, const int count, const float share) {
  int rest = static_cast<int>(static_cast<float>(count) * share);
  for (int i = 255; i > 0; --i) {
    rest -= histogram[static_cast<size_t>(i)];
    if (rest < 0) return static_cast<float>(i) / 255.0F;
  }
  return 0;
}

struct Paper {
  std::array<float, 3> color;  // Farbton des Papiers, hellster Kanal 1
  float level;  // Helligkeit im Ganzen
  std::vector<float> cells;  // Helligkeit im Raster
};

// Ein Schatten wird von Zelle zu Zelle allmählich dunkler, ein Bild oder schwarzer Balken schlagartig.
// Zellen ohne sichtbares Papier übernehmen den Wert ihrer Nachbarn.
void FillCells(std::vector<float> &cells, const float level) {

  std::vector<bool> known(cells.size());
  std::vector<size_t> queue;
  for (size_t i = 0; i < cells.size(); ++i) {
    if (cells[i] < level * 0.9F) continue;
    known[i] = true;
    queue.push_back(i);
  }
  const auto neighbours = [](const size_t i) {
    std::vector<size_t> result;
    const size_t column = i % kCells;
    if (column > 0) result.push_back(i - 1);
    if (column + 1 < kCells) result.push_back(i + 1);
    if (i >= kCells) result.push_back(i - kCells);
    if (i + kCells < static_cast<size_t>(kCells) * kCells) result.push_back(i + kCells);
    return result;
  };
  for (size_t next = 0; next < queue.size(); ++next) {
    const size_t i = queue[next];
    for (const size_t n : neighbours(i)) {
      if (known[n] || cells[n] < cells[i] * 0.8F) continue;
      known[n] = true;
      queue.push_back(n);
    }
  }
  for (size_t next = 0; next < queue.size(); ++next) {
    const size_t i = queue[next];
    for (const size_t n : neighbours(i)) {
      if (known[n]) continue;
      known[n] = true;
      cells[n] = cells[i];
      queue.push_back(n);
    }
  }

}

Paper MeasurePaper(const QImage &page) {

  std::array<int, 256> all{};
  std::vector<std::array<int, 256>> histograms(kCells * kCells);
  std::vector<int> counts(kCells * kCells);
  int count = 0;
  const int step = std::max(1, std::min(page.width(), page.height()) / 800);
  for (int y = 0; y < page.height(); y += step) {
    const QRgb *line = reinterpret_cast<const QRgb*>(page.constScanLine(y));
    const int row = static_cast<int>(static_cast<qint64>(y) * kCells / page.height());
    for (int x = 0; x < page.width(); x += step) {
      const size_t cell = static_cast<size_t>(row * kCells + static_cast<int>(static_cast<qint64>(x) * kCells / page.width()));
      const size_t value = static_cast<size_t>(Luma(line[x]) * 255.0F);
      ++all[value];
      ++histograms[cell][value];
      ++counts[cell];
      ++count;
    }
  }

  Paper paper;
  paper.level = Percentile(all, count, 0.3F);

  // Farbton aus den Punkten nahe der Papierhelligkeit
  double r = 0, g = 0, b = 0;
  for (int y = 0; y < page.height(); y += step) {
    const QRgb *line = reinterpret_cast<const QRgb*>(page.constScanLine(y));
    for (int x = 0; x < page.width(); x += step) {
      if (std::abs(Luma(line[x]) - paper.level) > 0.06F) continue;
      r += qRed(line[x]);
      g += qGreen(line[x]);
      b += qBlue(line[x]);
    }
  }
  const double highest = std::max({r, g, b, 1.0});
  paper.color = {static_cast<float>(std::max(r / highest, 0.5)), static_cast<float>(std::max(g / highest, 0.5)), static_cast<float>(std::max(b / highest, 0.5))};

  paper.cells.resize(kCells * kCells);
  for (size_t i = 0; i < paper.cells.size(); ++i) paper.cells[i] = counts[i] > 0 ? Percentile(histograms[i], counts[i], 0.3F) : 0;
  FillCells(paper.cells, paper.level);
  return paper;

}

}  // namespace

QImage DarkPage(const QImage &source) {

  if (source.isNull()) return QImage();
  QImage page = source.convertToFormat(QImage::Format_RGB32);
  const Paper paper = MeasurePaper(page);
  // Schon dunkle Vorlagen bleiben, wie sie sind.
  if (paper.level < 0.4F) return page;
  const bool clean = paper.level > 0.99F;

  const auto cell = [&paper](const int row, const int column) { return paper.cells[static_cast<size_t>(std::clamp(row, 0, kCells - 1) * kCells + std::clamp(column, 0, kCells - 1))]; };

  for (int y = 0; y < page.height(); ++y) {
    QRgb *line = reinterpret_cast<QRgb*>(page.scanLine(y));
    const float fy = (static_cast<float>(y) + 0.5F) * kCells / static_cast<float>(page.height()) - 0.5F;
    const int row = static_cast<int>(std::floor(fy));
    const float wy = fy - static_cast<float>(row);
    for (int x = 0; x < page.width(); ++x) {
      if (clean && (line[x] & 0xffffffU) == 0xffffffU) {
        line[x] = qRgb(30, 30, 30);
        continue;
      }
      float r = static_cast<float>(qRed(line[x])) / 255.0F;
      float g = static_cast<float>(qGreen(line[x])) / 255.0F;
      float b = static_cast<float>(qBlue(line[x])) / 255.0F;
      if (!clean) {
        const float fx = (static_cast<float>(x) + 0.5F) * kCells / static_cast<float>(page.width()) - 0.5F;
        const int column = static_cast<int>(std::floor(fx));
        const float wx = fx - static_cast<float>(column);
        const float level = (cell(row, column) * (1 - wx) + cell(row, column + 1) * wx) * (1 - wy) + (cell(row + 1, column) * (1 - wx) + cell(row + 1, column + 1) * wx) * wy;
        // Etwas unter dem Papierwert ist auch noch Papier, sonst bleibt Rauschen stehen.
        const float gain = 1.0F / (std::max(level, 0.2F) * 0.94F);
        r = std::min(1.0F, r * gain / paper.color[0]);
        g = std::min(1.0F, g * gain / paper.color[1]);
        b = std::min(1.0F, b * gain / paper.color[2]);
      }
      // Wahrgenommene Helligkeit umkehren und anheben, damit dünne Linien und graue Schrift deutlich bleiben.
      // Der Farbton bleibt, Textmarker werden zu dunklen Flächen, auf denen helle Noten lesbar sind.
      const float light = Luma(r, g, b);
      const float highest = std::max({r, g, b}) - light;
      const float lowest = light - std::min({r, g, b});
      const float dark = std::pow(std::max(0.0F, 1 - light), 0.65F);
      // Kräftige Farben etwas dunkler, sonst wären sie fast weiß.
      const float target = kPaper + dark * (kInk - kPaper) - 0.25F * (highest + lowest) * dark;
      float scale = 1;
      if (highest > 0) scale = std::min(scale, (1 - target) / highest);
      if (lowest > 0) scale = std::min(scale, target / lowest);
      const auto channel = [&](const float value) { return static_cast<int>(std::lround(std::clamp(target + (value - light) * scale, 0.0F, 1.0F) * 255.0F)); };
      line[x] = qRgb(channel(r), channel(g), channel(b));
    }
  }
  return page;

}
