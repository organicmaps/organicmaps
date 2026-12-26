#include "testing/testing.hpp"

#include "drape/depth_stencil_key.hpp"

namespace dp
{
UNIT_TEST(DepthStencilKey_FaceUpdates)
{
  DepthStencilKey key;
  key.SetStencilFunction(StencilFace::FrontAndBack, TestFunction::Greater);
  key.SetStencilActions(StencilFace::FrontAndBack, StencilAction::Zero, StencilAction::Replace, StencilAction::Keep);
  auto const both = key;
  key.SetStencilFunction(StencilFace::Front, TestFunction::Equal);
  key.SetStencilActions(StencilFace::Back, StencilAction::Invert, StencilAction::Increment, StencilAction::Decrement);
  auto const front = key.Front();
  auto const back = key.Back();
  TEST(front.m_function == TestFunction::Equal, ());
  TEST(front.m_fail == StencilAction::Zero, ());
  TEST(front.m_depthFail == StencilAction::Replace, ());
  TEST(front.m_pass == StencilAction::Keep, ());
  TEST(back.m_function == TestFunction::Greater, ());
  TEST(back.m_fail == StencilAction::Invert, ());
  TEST(back.m_depthFail == StencilAction::Increment, ());
  TEST(back.m_pass == StencilAction::Decrement, ());
  TEST(both < key, ());

  key.SetStencilActions(StencilFace::Back, StencilAction::Zero, StencilAction::Replace, StencilAction::Keep);
  key.SetStencilFunction(StencilFace::Front, TestFunction::Greater);
  TEST(key == both, ());
  key.m_stencilEnabled = true;
  TEST(both < key, ());
}
}  // namespace dp
