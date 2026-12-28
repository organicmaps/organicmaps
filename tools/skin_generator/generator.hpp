#pragma once

#include <QtCore/QString>

#include <cstdint>

namespace tools
{
struct SkinDpi
{
  char const * m_name;
  int m_size;
};

inline constexpr SkinDpi kSkinDpis[] = {{"mdpi", 18},  {"hdpi", 27},   {"xhdpi", 36},
                                        {"6plus", 43}, {"xxhdpi", 54}, {"xxxhdpi", 64}};

void BuildSkin(QString const & svgDir, int symbolSize, uint32_t maxTextureSize, QString const & outDir);
// All map styles share the icons in default/{light,dark}/symbols.
void BuildSkins(QString const & defaultDir, QString const & outputDir, QString const & theme);
}  // namespace tools
