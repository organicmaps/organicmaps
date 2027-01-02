#pragma once

#include <cstddef>
#include <string>

namespace base
{
class Cancellable;
}

namespace generator
{
namespace mwm_diff
{
inline constexpr size_t kMaxInflatedPatchSize = 64 * 1024 * 1024;

enum class DiffApplicationResult
{
  Ok,
  Failed,
  Cancelled,
};

// Makes a diff that, when applied to the mwm at |oldMwmPath|, will
// result in the mwm at |newMwmPath|. The diff is stored at |diffPath|.
// It is assumed that the files at |oldMwmPath| and |newMwmPath| are valid mwms.
// Returns true on success and false on failure.
bool MakeDiff(std::string const & oldMwmPath, std::string const & newMwmPath, std::string const & diffPath);

// The caller owns cleanup of the output on failure or cancellation.
DiffApplicationResult ApplyDiff(std::string const & oldMwmPath, std::string const & newMwmPath,
                                std::string const & diffPath, base::Cancellable const & cancellable,
                                size_t maxInflatedSize = kMaxInflatedPatchSize);

std::string DebugPrint(DiffApplicationResult result);
}  // namespace mwm_diff
}  // namespace generator
