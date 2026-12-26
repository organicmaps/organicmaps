#pragma once

#include "indexer/feature_meta.hpp"

using MetadataID = feature::Metadata::EType;
enum MWMEditorCellType
{
  MWMEditorCellTypeReportButton = MetadataID::FMD_COUNT + 1,
  MWMEditorCellTypeCategory,
  MWMEditorCellTypeAdditionalName,
  MWMEditorCellTypeAddAdditionalName,
  MWMEditorCellTypeAddAdditionalNamePlaceholder,
  MWMEditorCellTypeStreet,
  MWMEditorCellTypeBuilding,
  MWMEditorCellTypeNote,
};

// Combines MetadataID and MWMEditorCellType.
using MWMEditorCellID = std::underlying_type<MetadataID>::type;
