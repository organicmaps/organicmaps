#pragma once

#include "map/user_mark.hpp"
#include "map/user_mark_layer.hpp"

#include "kml/types.hpp"

#include "search/reverse_geocoder.hpp"

#include "drape/color.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

class Bookmark : public UserMark
{
  using Base = UserMark;

public:
  explicit Bookmark(m2::PointD const & ptOrg);

  explicit Bookmark(kml::BookmarkData && data);

  void SetData(kml::BookmarkData const & data);
  kml::BookmarkData const & GetData() const;

  search::ReverseGeocoder::RegionAddress const & GetAddress() const;
  void SetAddress(search::ReverseGeocoder::RegionAddress const & address);

  std::string GetPreferredName() const;

  kml::LocalizableString GetName() const;
  void SetName(kml::LocalizableString const & name);
  void SetName(std::string const & name, int8_t langCode);

  void SetCustomName(std::string const & customName);

  // Returns the preset color, or None for a custom-colored bookmark. A bookmark is a preset only for
  // imported or legacy data (e.g. a KML/GeoJSON named color, or a new bookmark seeded from the
  // last-edited / default color); the runtime pickers always store a custom color via SetColor().
  kml::PredefinedColor GetColor() const;
  // Sets an arbitrary custom color (forced opaque, clears the preset). Mirrors Track::SetColor.
  void SetColor(dp::Color color);
  // Explicit custom color, or nullopt for preset bookmarks (which resolve via GetColorConstant()).
  std::optional<dp::Color> GetCustomColor() const override;
  // Effective color used for rendering: the custom color if set, else the resolved preset color.
  dp::Color GetColorForRendering() const;

  m2::RectD GetViewport() const;

  std::string GetDescription() const;
  void SetDescription(std::string const & description);

  kml::Timestamp GetTimeStamp() const;
  void SetTimeStamp(kml::Timestamp timeStamp);

  uint8_t GetScale() const;
  void SetScale(uint8_t scale);

  drape_ptr<TitlesInfo> GetTitleDeclEx(settings::Placement p, dp::Color outlineColor) const override;
  df::DepthLayer GetDepthLayerEx(settings::Placement p) const override;

  dp::Anchor GetAnchor() const override;
  drape_ptr<SymbolNameZoomInfo> GetSymbolNames() const override;

  df::ColorConstant GetColorConstant() const override;

  kml::MarkGroupId GetGroupId() const override;
  bool HasCreationAnimation() const override { return true; }

  int GetMinZoom() const override { return m_data.m_minZoom; }

  // Whether m_data.m_properties suitable to fill "Key info" part of placepage.
  bool CanFillPlacePageMetadata() const;

  void Attach(kml::MarkGroupId groupId);
  void Detach();

private:
  drape_ptr<df::UserPointMark::SymbolNameZoomInfo> GetCustomSymbolNames() const;

  kml::BookmarkData m_data;
  kml::MarkGroupId m_groupId;
  search::ReverseGeocoder::RegionAddress m_address;
};

class BookmarkCategory : public UserMarkLayer
{
  using Base = UserMarkLayer;

public:
  BookmarkCategory(std::string const & name, kml::MarkGroupId groupId, bool autoSave);
  BookmarkCategory(kml::CategoryData && data, bool autoSave);

  kml::MarkGroupId GetID() const { return m_data.m_id; }

  void SetIsVisible(bool isVisible) override;
  void SetName(std::string const & name);
  void SetDescription(std::string const & desc);
  void SetFileName(std::string const & fileName) { m_file = fileName; }
  std::string GetName() const;
  std::string const & GetFileName() const { return m_file; }

  void EnableAutoSave(bool enable) { m_autoSave = enable; }
  bool IsAutoSaveEnabled() const { return m_autoSave; }

  kml::CategoryData const & GetCategoryData() const { return m_data; }

  void SetAccessRules(kml::AccessRules accessRules);
  void SetTags(std::vector<std::string> const & tags);
  void SetCustomProperty(std::string const & key, std::string const & value);

  void SetDirty(bool updateModificationDate) override;

  kml::Timestamp GetLastModifiedTime() const { return m_data.m_lastModified; }

  // For serdes to access protected UserMarkLayer sets.
  friend class BookmarkManager;

private:
  // A queued save owns its data after the category is removed. Share its cancellation state and serialize
  // deletion with an in-flight save so that neither can recreate the file after deletion has completed.
  struct FileSaveState
  {
    std::mutex m_mutex;
    std::atomic<size_t> m_pendingCount = 0;
    // Both flags are guarded by m_mutex.
    bool m_cancelled = false;
    // A failed save can leave the file older than the live category.
    bool m_saveFailed = false;
  };
  std::shared_ptr<FileSaveState> m_fileSaveState = std::make_shared<FileSaveState>();
  // Stores file name from which bookmarks were loaded.
  std::string m_file;
  bool m_autoSave = true;
  kml::CategoryData m_data;
};
