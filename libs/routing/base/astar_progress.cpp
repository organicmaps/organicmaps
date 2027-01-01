#include "routing/base/astar_progress.hpp"

#include "coding/point_coding.hpp"

#include "base/assert.hpp"
#include "base/math.hpp"

#include <algorithm>
#include <iterator>

namespace routing
{

double AStarSubProgress::CalcDistance(ms::LatLon const & from, ms::LatLon const & to)
{
  // Use very simple, naive and fast distance for progress, because the honest ms::DistanceOnEarth
  // is very time-consuming and *on top* of routing calculation, taking into account frequent progress calls.
  // We even added distance cache into RoadGeometry.
  return fabs(from.m_lon - to.m_lon) + fabs(from.m_lat - to.m_lat);
}

AStarSubProgress::AStarSubProgress(ms::LatLon const & start, ms::LatLon const & finish, double contributionCoef)
  : m_contributionCoef(contributionCoef)
  , m_finishPoint(finish)
{
  ASSERT_GREATER(m_contributionCoef, 0.0, ());

  m_fullDistance = CalcDistance(start, finish);
  m_forwardDistance = m_fullDistance;
  m_backwardDistance = m_fullDistance;
}

AStarSubProgress::AStarSubProgress(double contributionCoef) : m_contributionCoef(contributionCoef)
{
  ASSERT_NOT_EQUAL(m_contributionCoef, 0.0, ());
}

double AStarSubProgress::UpdateProgress(ms::LatLon const & current, ms::LatLon const & finish)
{
  // to avoid 0/0
  if (m_fullDistance < kMwmPointAccuracy)
    return m_currentProgress;

  double const dist = CalcDistance(current, finish);
  double & toUpdate = finish == m_finishPoint ? m_forwardDistance : m_backwardDistance;

  toUpdate = std::min(toUpdate, dist);

  double part = 2.0 - (m_forwardDistance + m_backwardDistance) / m_fullDistance;
  part = math::Clamp(part, 0.0, 1.0);
  double const newProgress = m_contributionCoef * part;

  m_currentProgress = std::max(newProgress, m_currentProgress);
  return m_currentProgress;
}

double AStarSubProgress::UpdateProgress(double subSubProgressValue) const
{
  return m_currentProgress + m_contributionCoef * subSubProgressValue;
}

void AStarSubProgress::Flush(double progress)
{
  m_currentProgress += m_contributionCoef * progress;
}

double AStarSubProgress::GetMaxContribution() const
{
  return m_contributionCoef;
}

// AStarProgress -------------------------------------------------------------------------

AStarProgress::AStarProgress(double begin, double end)
  : m_beginPercentValue(begin)
  , m_lastPercentValue(begin)
  , m_reportedPercentValue(begin)
{
  ASSERT(0.0 <= begin && begin < end && end <= kMaxPercent, (begin, end));
  m_subProgresses.emplace_back(AStarSubProgress((end - begin) / 100.0));
}

AStarProgress::~AStarProgress()
{
  CHECK(std::next(m_subProgresses.begin()) == m_subProgresses.end(), ());
}

void AStarProgress::AppendSubProgress(AStarSubProgress const & subProgress)
{
  m_subProgresses.emplace_back(subProgress);
}

void AStarProgress::DropLastSubProgress()
{
  CHECK(!m_subProgresses.empty(), ());
  m_subProgresses.pop_back();
}

void AStarProgress::PushAndDropLastSubProgress()
{
  CHECK_GREATER(m_subProgresses.size(), 1, ());
  auto prevLast = std::prev(std::prev(m_subProgresses.end()));

  prevLast->Flush(m_subProgresses.back().GetMaxContribution());
  DropLastSubProgress();
  UpdateLastPercent(m_subProgresses.back().GetProgress());
}

double AStarProgress::UpdateProgress(ms::LatLon const & current, ms::LatLon const & end)
{
  UpdateLastPercent(m_subProgresses.back().UpdateProgress(current, end));
  return m_lastPercentValue;
}

void AStarProgress::UpdateLastPercent(double lastSubProgressValue)
{
  double newProgress = lastSubProgressValue;
  for (auto it = std::next(m_subProgresses.rbegin()); it != m_subProgresses.rend(); ++it)
    newProgress = it->UpdateProgress(newProgress);

  m_lastPercentValue = std::max(m_lastPercentValue, m_beginPercentValue + newProgress * 100.0);

  ASSERT(m_lastPercentValue < kMaxPercent || AlmostEqualAbs(m_lastPercentValue, kMaxPercent, 1e-5 /* eps */),
         (m_lastPercentValue, kMaxPercent));

  m_lastPercentValue = std::min(m_lastPercentValue, kMaxPercent);
}

std::optional<double> AStarProgress::GetPercentToReport()
{
  double constexpr kReportInterval = 0.5;
  if (m_lastPercentValue - m_reportedPercentValue <= kReportInterval)
    return {};

  m_reportedPercentValue = m_lastPercentValue;
  return m_reportedPercentValue;
}
}  // namespace routing
