#pragma once

#include "drape/graphics_context.hpp"

#include <compare>
#include <cstdint>

namespace dp
{
struct DepthStencilKey
{
  bool m_depthEnabled = false;
  bool m_stencilEnabled = false;
  TestFunction m_depthFunction = TestFunction::Always;

  auto operator<=>(DepthStencilKey const &) const = default;

  void SetStencilFunction(StencilFace face, TestFunction function)
  {
    SetStencil(face, 0xff000000, static_cast<uint32_t>(function) << 24);
  }

  void SetStencilActions(StencilFace face, StencilAction fail, StencilAction depthFail, StencilAction pass)
  {
    SetStencil(
        face, 0x00ffffff,
        (static_cast<uint32_t>(fail) << 16) | (static_cast<uint32_t>(depthFail) << 8) | static_cast<uint32_t>(pass));
  }

  struct Stencil
  {
    TestFunction m_function;
    StencilAction m_fail;
    StencilAction m_depthFail;
    StencilAction m_pass;
  };

  Stencil Front() const { return Unpack(static_cast<uint32_t>(m_stencil)); }
  Stencil Back() const { return Unpack(static_cast<uint32_t>(m_stencil >> 32)); }

private:
  // The front face occupies the low word. Each face stores function, fail, depth fail and pass, high byte first.
  uint64_t m_stencil = 0;

  void SetStencil(StencilFace face, uint64_t mask, uint64_t value)
  {
    if (face != StencilFace::Back)
      m_stencil = (m_stencil & ~mask) | value;
    if (face != StencilFace::Front)
      m_stencil = (m_stencil & ~(mask << 32)) | (value << 32);
  }

  static Stencil Unpack(uint32_t state)
  {
    return {static_cast<TestFunction>(state >> 24), static_cast<StencilAction>((state >> 16) & 0xff),
            static_cast<StencilAction>((state >> 8) & 0xff), static_cast<StencilAction>(state & 0xff)};
  }
};
}  // namespace dp
