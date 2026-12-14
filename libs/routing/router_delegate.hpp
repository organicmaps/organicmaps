#pragma once

#include "routing/routing_callbacks.hpp"
#include "routing/routing_options.hpp"

#include "geometry/latlon.hpp"

#include "base/cancellable.hpp"
#include "base/timer.hpp"

#include <mutex>
#include <optional>

namespace routing
{
class RouterDelegate
{
public:
  static auto constexpr kNoTimeout = std::numeric_limits<uint32_t>::max();

  RouterDelegate();
  explicit RouterDelegate(std::optional<RoutingOptions> routingOptions, bool allowAdjustment = true);

  /// Avoidance options for this request. If unset, IndexRouter loads the saved settings.
  std::optional<RoutingOptions> GetRoutingOptions() const { return m_routingOptions; }
  bool AllowAdjustment() const { return m_allowAdjustment; }

  /// Set routing progress. Waits current progress status from 0 to 100.
  void OnProgress(float progress) const;
  void OnPointCheck(ms::LatLon const & point) const;

  void SetProgressCallback(ProgressCallback const & progressCallback);
  void SetPointCheckCallback(PointCheckCallback const & pointCallback);

  void SetTimeout(uint32_t timeoutSec);

  base::Cancellable const & GetCancellable() const { return m_cancellable; }
  void Reset() { return m_cancellable.Reset(); }
  void Cancel() { return m_cancellable.Cancel(); }
  bool IsCancelled() const { return m_cancellable.IsCancelled(); }

private:
  ProgressCallback m_progressCallback;
  PointCheckCallback m_pointCallback;

  std::optional<RoutingOptions> const m_routingOptions;
  bool const m_allowAdjustment;
  base::Cancellable m_cancellable;
};
}  //  namespace routing
