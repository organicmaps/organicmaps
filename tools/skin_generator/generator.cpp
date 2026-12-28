#include "generator.hpp"

#include "geometry/packer.hpp"

#include <QtCore/QDir>
#include <QtCore/QSaveFile>
#include <QtCore/QXmlStreamWriter>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtSvg/QSvgRenderer>

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <vector>

namespace tools
{
namespace
{
struct Symbol
{
  QString m_name;
  QString m_path;
  QSize m_size;
  m2::Packer::handle_t m_handle = {};
};

void LoadSvg(QSvgRenderer & svg, QString const & path)
{
  if (!svg.load(path) || svg.defaultSize().isEmpty())
    throw std::runtime_error("Cannot load SVG symbol " + path.toStdString());
}

void WriteIndex(QString const & path, QSize size, std::vector<Symbol> const & symbols, m2::Packer const & packer)
{
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write("<!DOCTYPE skin>\n") < 0)
    throw std::runtime_error("Cannot write " + path.toStdString());

  // A fixed attribute order keeps the generated XML reproducible.
  QXmlStreamWriter writer(&file);
  writer.setAutoFormatting(true);
  writer.setAutoFormattingIndent(1);
  writer.writeStartElement("root");
  writer.writeStartElement("file");
  writer.writeAttribute("height", QString::number(size.height()));
  writer.writeAttribute("width", QString::number(size.width()));
  for (auto const & symbol : symbols)
  {
    auto const r = packer.find(symbol.m_handle).second;
    writer.writeEmptyElement("symbol");
    writer.writeAttribute("maxX", QString::number(r.maxX()));
    writer.writeAttribute("maxY", QString::number(r.maxY()));
    writer.writeAttribute("minX", QString::number(r.minX()));
    writer.writeAttribute("minY", QString::number(r.minY()));
    writer.writeAttribute("name", symbol.m_name.toLower());
  }
  writer.writeEndElement();
  writer.writeEndElement();
  writer.writeEndDocument();
  if (writer.hasError() || !file.commit())
    throw std::runtime_error("Cannot write " + path.toStdString());
}
}  // namespace

void BuildSkin(QString const & svgDir, int symbolSize, uint32_t maxTextureSize, QString const & outDir)
{
  QDir const dir(svgDir);
  auto const files = dir.entryList({"*.svg"}, QDir::Files, QDir::NoSort);
  if (files.isEmpty())
    throw std::runtime_error("No SVG symbols in " + svgDir.toStdString());

  QSvgRenderer svg;
  std::vector<Symbol> symbols;
  symbols.reserve(files.size());
  uint32_t side = 0;
  for (auto const & file : files)
  {
    auto const path = dir.filePath(file);
    LoadSvg(svg, path);
    // Medium icons are 18px at mdpi. Leave two transparent pixels around each symbol.
    auto const size = svg.defaultSize() * (symbolSize / 18.0) + QSize(4, 4);
    side = std::max(side, static_cast<uint32_t>(std::max(size.width(), size.height())));
    symbols.push_back({file.chopped(4), path, size});
  }
  std::sort(symbols.begin(), symbols.end(), [](Symbol const & a, Symbol const & b)
  {
    if (a.m_size.height() != b.m_size.height())
      return a.m_size.height() > b.m_size.height();
    return a.m_name > b.m_name;
  });

  uint32_t width = std::bit_ceil(side);
  uint32_t height = width;
  bool overflow;
  m2::Packer packer;
  while (true)
  {
    if (width > maxTextureSize || height > maxTextureSize)
      throw std::runtime_error("Symbols do not fit into the maximum texture size " + std::to_string(maxTextureSize));

    packer = m2::Packer(width, height);
    overflow = false;
    packer.addOverflowFn([&overflow] { overflow = true; }, 10);
    for (auto & symbol : symbols)
    {
      symbol.m_handle = packer.pack(symbol.m_size.width(), symbol.m_size.height());
      if (overflow)
        break;
    }
    if (!overflow)
      break;
    if (width == height)
      width *= 2;
    else
      height *= 2;
  }

  QImage image(width, height, QImage::Format_ARGB32);
  if (image.isNull())
    throw std::runtime_error("Cannot allocate symbol atlas");
  image.fill(Qt::transparent);
  // Pin DPI metadata independently of the host screen.
  image.setDotsPerMeterX(2835);
  image.setDotsPerMeterY(2835);
  QPainter painter(&image);
  for (auto const & symbol : symbols)
  {
    auto const r = packer.find(symbol.m_handle).second;
    QRect const rect(r.minX() + 2, r.minY() + 2, r.SizeX() - 4, r.SizeY() - 4);
    painter.setClipRect(rect);
    LoadSvg(svg, symbol.m_path);
    svg.render(&painter, rect);
  }
  painter.end();

  if (!QDir().mkpath(outDir) || !image.save(outDir + "/symbols.png"))
    throw std::runtime_error("Cannot write symbol atlas to " + outDir.toStdString());
  WriteIndex(outDir + "/symbols.xml", image.size(), symbols, packer);
}

void BuildSkins(QString const & defaultDir, QString const & outputDir, QString const & theme)
{
  auto const svgDir = defaultDir + "/" + theme + "/symbols";
  for (auto const & dpi : kSkinDpis)
    BuildSkin(svgDir, dpi.m_size, 4096, outputDir + "/" + dpi.m_name + "/" + theme);
}
}  // namespace tools
