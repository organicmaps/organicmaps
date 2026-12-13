#pragma once

#include "storage/downloader_queue_interface.hpp"
#include "storage/queued_country.hpp"
#include "storage/storage_defines.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

namespace storage
{
template <typename TaskInfo>
class BackgroundDownloaderQueue : public QueueInterface
{
public:
  using ForEachTaskInfoTypeFunction = std::function<void(TaskInfo const & info)>;

  bool IsEmpty() const override { return m_queue.empty(); }

  size_t Count() const override { return m_queue.size(); }

  bool Contains(CountryId const & country) const override { return m_queue.find(country) != m_queue.cend(); }

  void ForEachCountry(ForEachCountryFunction const & fn) const override
  {
    for (auto const & item : m_queue)
      fn(item.second.m_queuedCountry);
  }

  void ForEachTaskInfo(ForEachTaskInfoTypeFunction const & fn) const
  {
    for (auto const & item : m_queue)
      if (item.second.m_taskInfo)
        fn(*item.second.m_taskInfo);
  }

  std::weak_ptr<int> Append(QueuedCountry const & country)
  {
    auto const [it, inserted] = m_queue.try_emplace(country.GetCountryId(), country);
    ASSERT(inserted, (country.GetCountryId()));
    std::weak_ptr<int> const lifetime = it->second.m_lifetime;
    // Notify with the caller's country so removing the queue entry cannot invalidate the notification.
    country.OnCountryInQueue();
    return lifetime;
  }

  void SetTaskInfoForCountryId(CountryId const & countryId, TaskInfo const & taskInfo)
  {
    auto const it = m_queue.find(countryId);
    CHECK(it != m_queue.cend(), ());

    it->second.m_taskInfo = taskInfo;
  }

  std::optional<TaskInfo> GetTaskInfoForCountryId(CountryId const & countryId) const
  {
    auto const it = m_queue.find(countryId);
    if (it == m_queue.cend())
      return {};

    return it->second.m_taskInfo;
  }

  QueuedCountry & GetCountryById(CountryId const & countryId) { return m_queue.at(countryId).m_queuedCountry; }

  void Remove(CountryId const & countryId) { m_queue.erase(countryId); }

  void Clear() { m_queue.clear(); }

private:
  struct TaskData
  {
    explicit TaskData(QueuedCountry const & country) : m_queuedCountry(country) {}

    QueuedCountry m_queuedCountry;
    std::optional<TaskInfo> m_taskInfo;
    // Notification copies must not extend the lifetime of a removed queue entry.
    std::shared_ptr<int> const m_lifetime = std::make_shared<int>(0);
  };

  std::unordered_map<CountryId, TaskData> m_queue;
};
}  // namespace storage
