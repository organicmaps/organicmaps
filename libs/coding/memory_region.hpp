#pragma once

#include "coding/reader.hpp"

#include "base/macros.hpp"

#include <utility>
#include <vector>

class CopiedMemoryRegion : public MemoryRegion
{
public:
  explicit CopiedMemoryRegion(std::vector<uint8_t> && buffer) : m_buffer(std::move(buffer)) {}

  // MemoryRegion overrides:
  uint64_t Size() const override { return m_buffer.size(); }
  uint8_t const * ImmutableData() const override { return m_buffer.data(); }

  uint8_t * MutableData() { return m_buffer.data(); }

private:
  std::vector<uint8_t> m_buffer;

  DISALLOW_COPY(CopiedMemoryRegion);
};
