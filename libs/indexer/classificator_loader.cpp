#include "indexer/classificator_loader.hpp"
#include "indexer/classificator.hpp"
#include "indexer/drawing_rules.hpp"
#include "indexer/drules_format.hpp"
#include "indexer/map_style_reader.hpp"

#include "platform/platform.hpp"

#include "coding/reader.hpp"
#include "coding/reader_streambuf.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/logging.hpp"

#include <iostream>
#include <memory>
#include <string>

namespace
{
void ReadCommon(Classificator & c, std::unique_ptr<Reader> classificator, std::unique_ptr<Reader> types)
{
  c.Clear();

  {
    ReaderStreamBuf buffer(std::move(classificator));

    std::istream s(&buffer);
    c.ReadClassificator(s);
  }

  {
    ReaderStreamBuf buffer(std::move(types));

    std::istream s(&buffer);
    c.ReadTypesMapping(s);
  }
}

using VariantsT = buffer_vector<MapStyle, 2>;

// Styles that share one family file; light and dark are loaded together so that switching between
// them (e.g. auto day/night) needs no extra I/O.
VariantsT FamilyVariants(MapStyle style)
{
  switch (style)
  {
  case MapStyleDefaultLight:
  case MapStyleDefaultDark: return {MapStyleDefaultLight, MapStyleDefaultDark};
  case MapStyleVehicleLight:
  case MapStyleVehicleDark: return {MapStyleVehicleLight, MapStyleVehicleDark};
  case MapStyleOutdoorsLight:
  case MapStyleOutdoorsDark: return {MapStyleOutdoorsLight, MapStyleOutdoorsDark};
  case MapStyleMerged: return {MapStyleMerged};
  case MapStyleCount: break;
  }
  UNREACHABLE();
}

// A family is published only once all its variants are resident. During a live reload
// readers must be idle and the type tree must keep its existing nodes.
void LoadFamily(MapStyle style, bool reloadRules = false)
{
  auto const variants = FamilyVariants(style);
  if (reloadRules)
    for (auto const variant : variants)
      CHECK(classif(variant).IsLoaded(), ("Reload requires a resident family", variant));

  auto const fmt = drule::DecodeRules(variants.front());
  for (auto const variant : variants)
  {
    auto & c = classif(variant);
    if (reloadRules)
      c.GetMutableRoot()->ClearDrawingRules();
    else
      ReadCommon(c, GetPlatform().GetReader("classificator.txt"), GetPlatform().GetReader("types.txt"));
    drule::GetRules(variant).LoadFromFormat(fmt, GetStyleReader().GetDrawingRulesVariant(variant), c);
    c.SetLoaded(true);
  }
}
}  // namespace

namespace classificator
{
bool IsStyleLoaded(MapStyle mapStyle)
{
  return classif(mapStyle).IsLoaded();
}

void EnsureStyleLoaded(MapStyle mapStyle)
{
  if (!classif(mapStyle).IsLoaded())
    LoadFamily(mapStyle);
}

void Load()
{
  LOG(LDEBUG, ("Reading of classificator started"));

  // Load the current and outdoors families. Hiking and cycling relations can explicitly use
  // outdoors rules. Other families load on demand.
  for (size_t i = 0; i < MapStyleCount; ++i)
    classif(static_cast<MapStyle>(i)).SetLoaded(false);

  LoadFamily(GetStyleReader().GetCurrentStyle());
  EnsureStyleLoaded(MapStyleOutdoorsLight);

  LOG(LDEBUG, ("Reading of classificator finished"));
}

void ReloadDrawingRules()
{
  CHECK(GetStyleReader().IsDesignerMode(), ("Live rule reload is for Designer"));
  LoadFamily(GetStyleReader().GetCurrentStyle(), true /* reloadRules */);
}

void LoadTypes(std::string const & classificatorFileStr, std::string const & typesFileStr)
{
  ReadCommon(classif(),
             std::make_unique<MemReaderWithExceptions>(classificatorFileStr.data(), classificatorFileStr.size()),
             std::make_unique<MemReaderWithExceptions>(typesFileStr.data(), typesFileStr.size()));
}
}  // namespace classificator
