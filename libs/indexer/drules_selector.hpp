#pragma once

#include <memory>
#include <string>
#include <vector>

class Classificator;
class FeatureType;

namespace drule
{

class ISelector
{
public:
  virtual ~ISelector() = default;

  virtual bool Test(FeatureType & ft, int zoom) const = 0;
};

// Builds a selector that requires every expression to match.
std::unique_ptr<ISelector> ParseSelector(std::vector<std::string> const & strs, Classificator const & classificator);

}  // namespace drule
