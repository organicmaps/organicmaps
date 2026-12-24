#pragma once
#include "routing/routing_exceptions.hpp"

#include "routing_common/num_mwm_id.hpp"

#include "indexer/data_source.hpp"

#include "base/cancellable.hpp"
#include "base/lru_cache.hpp"

#include <map>
#include <unordered_map>
#include <utility>

namespace routing
{
// Main purpose is to take and hold MwmHandle-s here (readers and caches).
// Routing works in a separate threads and doesn't interfere within route calculation process.
/// @note It is not thread-safe, every thread should have its own one, see MakeForThread.
class MwmDataSource
{
  DataSource & m_dataSource;
  std::shared_ptr<NumMwmIds> m_numMwmIDs;
  std::unordered_map<NumMwmId, MwmSet::MwmHandle> m_handles;

  // Used for FeaturesRoadGraph in openlr only.
  std::map<MwmSet::MwmId, MwmSet::MwmHandle> m_handles2;

  // Cache is important for Cross-Mwm routing, where we need at least 2 sources simultaneously.
  LruCache<MwmSet::MwmId, std::unique_ptr<FeatureSource>> m_featureSources{4};

  base::Cancellable const * m_cancellable = nullptr;

  MwmSet::MwmHandle const * GetHandleSafe(NumMwmId numMwmId)
  {
    ASSERT(m_numMwmIDs, ());
    auto it = m_handles.find(numMwmId);
    if (it == m_handles.end())
    {
      auto handle = m_dataSource.GetMwmHandleByCountryFile(m_numMwmIDs->GetFile(numMwmId));
      // A map update cancels the calculation before it registers the new version: a handle taken after
      // the cancellation can have a version other than the taken handles and the cached route.
      if (m_cancellable && m_cancellable->IsCancelled())
        MYTHROW(RoutingException, ("Route calculation is cancelled."));
      if (!handle.IsAlive())
        return nullptr;

      it = m_handles.emplace(numMwmId, std::move(handle)).first;
    }
    return &(it->second);
  }

  /// Takes the handle for |mwmId|'s country, if not taken yet.
  /// Throws if the handle has another version: the mwm was updated during route calculation.
  std::pair<NumMwmId, MwmSet::MwmHandle const &> GetIdAndHandle(MwmSet::MwmId const & mwmId)
  {
    ASSERT(m_numMwmIDs, ());
    ASSERT(mwmId.GetInfo(), ());
    auto const numMwmId = m_numMwmIDs->GetId(mwmId.GetInfo()->GetLocalFile().GetCountryFile());
    auto const & handle = GetHandle(numMwmId);
    if (handle.GetId() != mwmId)
      MYTHROW(RoutingException, ("Mwm", mwmId, "was updated during route calculation."));
    return {numMwmId, handle};
  }

  MwmDataSource(DataSource & dataSource, std::shared_ptr<NumMwmIds> numMwmIDs, base::Cancellable const * cancellable)
    : m_dataSource(dataSource)
    , m_numMwmIDs(std::move(numMwmIDs))
    , m_cancellable(cancellable)
  {}

public:
  /// @param[in]  numMwmIDs Can be null, if won't call NumMwmId functions.
  MwmDataSource(DataSource & dataSource, std::shared_ptr<NumMwmIds> numMwmIDs)
    : m_dataSource(dataSource)
    , m_numMwmIDs(std::move(numMwmIDs))
  {}

  /// @return The same source for another thread, which takes its own handles.
  MwmDataSource MakeForThread() const { return {m_dataSource, m_numMwmIDs, m_cancellable}; }

  /// A cancelled route calculation takes no new handles, see GetHandleSafe. FreeHandles resets |cancellable|.
  void SetCancellable(base::Cancellable const & cancellable) { m_cancellable = &cancellable; }

  void FreeHandles()
  {
    m_featureSources.Clear();
    m_handles.clear();
    m_handles2.clear();
    m_cancellable = nullptr;
  }

  bool IsLoaded(platform::CountryFile const & file) const { return m_dataSource.IsLoaded(file); }

  enum SectionStatus
  {
    MwmNotLoaded,
    SectionExists,
    NoSection,
  };

  MwmSet::MwmHandle const & GetHandle(NumMwmId numMwmId)
  {
    auto const * handle = GetHandleSafe(numMwmId);
    if (!handle)
      MYTHROW(RoutingException, ("Mwm", m_numMwmIDs->GetFile(numMwmId), "cannot be loaded."));
    return *handle;
  }

  MwmValue const & GetMwmValue(NumMwmId numMwmId) { return *GetHandle(numMwmId).GetValue(); }

  SectionStatus GetSectionStatus(NumMwmId numMwmId, std::string const & section)
  {
    auto const * handle = GetHandleSafe(numMwmId);
    if (!handle)
      return MwmNotLoaded;
    return handle->GetValue()->m_cont.IsExist(section) ? SectionExists : NoSection;
  }

  MwmSet::MwmId GetMwmId(NumMwmId numMwmId) const
  {
    ASSERT(m_numMwmIDs, ());
    // The mwm can be updated during route calculation: keep the version of the taken handle.
    auto const it = m_handles.find(numMwmId);
    if (it != m_handles.end())
      return it->second.GetId();
    return m_dataSource.GetMwmIdByCountryFile(m_numMwmIDs->GetFile(numMwmId));
  }

  /// Takes the handle for |mwmId|'s country, see GetIdAndHandle.
  NumMwmId GetNumMwmId(MwmSet::MwmId const & mwmId) { return GetIdAndHandle(mwmId).first; }

  template <class FnT>
  void ForEachStreet(FnT && fn, m2::RectD const & rect)
  {
    m_dataSource.ForEachInRect(fn, rect, scales::GetUpperScale());
  }

  // Scans features of a single MWM covered by the aggregated |covering| (built at GetUpperScale()).
  template <class FnT>
  void ForEachInCovering(FnT && fn, covering::AggCovering & covering, MwmSet::MwmId const & mwmId)
  {
    m_dataSource.ForEachInCoveringForMWM(fn, covering, scales::GetUpperScale(), mwmId);
  }

  MwmSet::MwmHandle const & GetHandle(MwmSet::MwmId const & mwmId)
  {
    if (m_numMwmIDs)
    {
      return GetIdAndHandle(mwmId).second;
    }
    else
    {
      auto it = m_handles2.find(mwmId);
      if (it == m_handles2.end())
      {
        auto handle = m_dataSource.GetMwmHandleById(mwmId);
        if (!handle.IsAlive())
          MYTHROW(RoutingException, ("Mwm", mwmId.GetInfo()->GetCountryName(), "cannot be loaded."));

        it = m_handles2.emplace(mwmId, std::move(handle)).first;
      }
      return it->second;
    }
  }

  std::unique_ptr<FeatureType> GetFeature(FeatureID const & id)
  {
    bool found = false;
    auto & ptr = m_featureSources.Find(id.m_mwmId, found);
    if (!found)
      ptr = m_dataSource.CreateFeatureSource(GetHandle(id.m_mwmId));

    /// @todo Should we also retrieve "modified" features here?
    return ptr->GetOriginalFeature(id.m_index);
  }
};
}  // namespace routing
