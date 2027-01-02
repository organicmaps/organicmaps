#pragma once

#include "routing/checkpoints.hpp"
#include "routing/regions_decl.hpp"
#include "routing/router_delegate.hpp"
#include "routing/segment.hpp"

#include "base/thread.hpp"

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace routing
{
class IndexGraphStarter;

// Encapsulates routing thread for generating all the mwms through which passes the route between
// |checkpoints|.
class RegionsRouter : public threads::IRoutine
{
public:
  RegionsRouter(CountryFileGetterFn const & countryFileGetter, std::shared_ptr<NumMwmIds> numMwmIds,
                DataSource & dataSource, RouterDelegate const & delegate, Checkpoints const & checkpoints);

  void Do() override;

  std::set<std::string> MoveMwmNames() { return std::move(m_mwmNames); }

private:
  /// @return False if there is no path or the search is cancelled.
  bool CalculateSubrouteNoLeapsMode(IndexGraphStarter & starter, std::vector<Segment> & subroute);

  CountryFileGetterFn const m_countryFileGetterFn;
  std::shared_ptr<NumMwmIds> m_numMwmIds;
  DataSource & m_dataSource;
  Checkpoints const m_checkpoints;
  std::set<std::string> m_mwmNames;

  RouterDelegate const & m_delegate;
};
}  // namespace routing
