#pragma once

#include "routing/router.hpp"

#include <string>

namespace routing
{

class RulerRouter : public IRouter
{
  std::string GetName() const override { return {"ruler-router"}; }
  void ClearState() override {}
  void SetGuides(GuidesTracks && guides) override {}
  bool IsTrafficSensitive() const override { return false; }

  RouterResultCode CalculateRoute(Checkpoints const & checkpoints, m2::PointD const & startDirection,
                                  RouteAdjustmentContextPtr const & adjustmentContext, bool needAlternatives,
                                  RouterDelegate const & delegate, RoutesResult & result) override;
  bool FindClosestProjectionToRoad(m2::PointD const & point, m2::PointD const & direction, double radius,
                                   EdgeProj & proj) override;

  // Do we need guides in this router?
  // GuidesConnections m_guides;
};
}  // namespace routing
