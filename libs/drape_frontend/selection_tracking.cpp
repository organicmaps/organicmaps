#include "drape_frontend/selection_tracking.hpp"

#include <algorithm>

namespace df
{
m2::PointD SelectionTrackInfo::CalcOffset(m2::RectD const & oldViewport, m2::RectD const & newViewport,
                                          m2::RectD const & rect, m2::PointD const & pos, double margin)
{
  if (m_snapSides.x == 0)
    m_startPos.x = pos.x;
  if (m_snapSides.y == 0)
    m_startPos.y = pos.y;

  // Keep the margin only as far as the visible area allows. Give up if the selection itself does not fit.
  auto const marginX = std::min(margin, (newViewport.SizeX() - (rect.SizeX() - 2.0 * margin)) / 2.0);
  auto const marginY = std::min(margin, (newViewport.SizeY() - (rect.SizeY() - 2.0 * margin)) / 2.0);
  if (marginX < 0.0 || marginY < 0.0)
    return m2::PointD::Zero();
  m2::RectD fitRect = rect;
  fitRect.Inflate(marginX - margin, marginY - margin);

  m2::PointD offset(0.0, 0.0);
  bool const fits = newViewport.IsRectInside(fitRect);
  if ((!fits && oldViewport.IsIntersect(fitRect)) || (fits && m_snapSides != m2::PointI::Zero()))
  {
    // In case the rect of the selection is [partly] hidden, scroll the map to keep it visible.
    // In case the rect of the selection is visible after the map scrolling,
    // try to rollback part of that scrolling to return the map to its original position.
    if (fitRect.minX() < newViewport.minX() || m_snapSides.x < 0)
    {
      offset.x = std::max(m_startPos.x - pos.x, newViewport.minX() - fitRect.minX());
      m_snapSides.x = -1;
    }
    else if (fitRect.maxX() > newViewport.maxX() || m_snapSides.x > 0)
    {
      offset.x = std::min(m_startPos.x - pos.x, newViewport.maxX() - fitRect.maxX());
      m_snapSides.x = 1;
    }

    if (fitRect.minY() < newViewport.minY() || m_snapSides.y < 0)
    {
      offset.y = std::max(m_startPos.y - pos.y, newViewport.minY() - fitRect.minY());
      m_snapSides.y = -1;
    }
    else if (fitRect.maxY() > newViewport.maxY() || m_snapSides.y > 0)
    {
      offset.y = std::min(m_startPos.y - pos.y, newViewport.maxY() - fitRect.maxY());
      m_snapSides.y = 1;
    }
  }
  return offset;
}
}  // namespace df
