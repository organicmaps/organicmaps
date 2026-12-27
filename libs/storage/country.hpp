#pragma once

#include "storage/storage_defines.hpp"

#include "platform/country_defines.hpp"

#include "base/assert.hpp"

namespace storage
{
/// Nodes sharing a country ID represent the same map or group under different parents.
/// File and subtree lookups can use any occurrence. Parent lookups need all occurrences.
class Country
{
public:
  Country() = default;
  explicit Country(CountryId const & name) : m_name(name) {}

  void SetFile(platform::CountryFile && file)
  {
    m_file = std::move(file);
    ASSERT_EQUAL(m_file.GetName(), m_name, ());
  }
  void SetSubtreeAttrs(MwmCounter subtreeMwmNumber, MwmSize subtreeMwmSizeBytes)
  {
    m_subtreeMwmNumber = subtreeMwmNumber;
    m_subtreeMwmSizeBytes = subtreeMwmSizeBytes;
  }
  MwmCounter GetSubtreeMwmCounter() const { return m_subtreeMwmNumber; }
  MwmSize GetSubtreeMwmSizeBytes() const { return m_subtreeMwmSizeBytes; }

  platform::CountryFile const & GetFile() const { return m_file; }
  CountryId const & Name() const { return m_name; }

private:
  CountryId m_name;
  /// Empty for groups.
  platform::CountryFile m_file;
  /// A leaf counts its own map and file size.
  MwmCounter m_subtreeMwmNumber = 0;
  MwmSize m_subtreeMwmSizeBytes = 0;
};
}  // namespace storage
