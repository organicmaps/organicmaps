#pragma once

#include "storage/country.hpp"
#include "storage/storage_defines.hpp"

#include "base/buffer_vector.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace storage
{
/// Built in depth-first order. A disputed region has one node for each parent.
class CountryTree
{
public:
  class Node
  {
  public:
    using NodeCallback = std::function<void(Node const &)>;

    Node(Country && value, Node * parent) : m_value(std::move(value)), m_parent(parent) {}

    Country const & Value() const { return m_value; }
    Country & Value() { return m_value; }

    /// Follow the last child down to the requested parent. Level 1 adds a direct child.
    Node * AddAtDepth(size_t level, Country && value);

    bool HasParent() const { return m_parent != nullptr; }

    bool IsRoot() const { return !HasParent(); }

    Node const & Parent() const;
    CountryId ParentId() const { return HasParent() ? m_parent->Value().Name() : kInvalidCountryId; }

    Node const & Child(size_t index) const;

    size_t ChildrenCount() const { return m_children.size(); }

    bool IsLeaf() const { return ChildrenCount() == 0; }

    void ForEachChild(NodeCallback const & f) const;
    void ForEachDescendant(NodeCallback const & f) const;
    void ForEachInSubtree(NodeCallback const & f) const;
    void ForEachAncestorExceptForTheRoot(NodeCallback const & f) const;

  private:
    Node * Add(Country && value);

    Country m_value;

    /// \brief m_children contains all first generation descendants of the node.
    /// Note. Once created the order of elements of |m_children| should not be changed.
    /// See implementation of AddAtDepth and Add methods for details.
    std::vector<std::unique_ptr<Node>> m_children;
    Node * m_parent;
  };

  bool IsEmpty() const { return m_countryTree == nullptr; }

  Node const & GetRoot() const;

  Country & AddAtDepth(size_t level, Country && value);

  /// Deletes all children and makes tree empty
  void Clear();

  using NodesBufferT = buffer_vector<Node const *, 4>;
  /// Returns every occurrence of the ID in insertion order.
  void Find(CountryId const & key, NodesBufferT & found) const;

  Node const * FindFirst(CountryId const & key) const;

private:
  std::unique_ptr<Node> m_countryTree;
  std::multimap<CountryId, Node *> m_countryTreeMap;
};

struct CountriesInfo
{
  /**
   * @brief Mapping from countryId to the list of names of
   * geographical objects (such as countries) that encompass this countryId.
   * @note Affiliations are inherited from ancestors of the countryId in country tree.
   * Initialized with data of countries.json (field "affiliations").
   * Once filled, they are not changed.
   */
  Affiliations m_affiliations;
  CountryNameSynonyms m_countryNameSynonyms;

  std::unordered_map<CountryId, std::string> m_mwmToOld;

  void Clear()
  {
    m_affiliations.clear();
    m_countryNameSynonyms.clear();
    m_mwmToOld.clear();
  }
};

/// @return version of country file or -1 if error was encountered
int64_t LoadCountriesFromBuffer(std::string const & buffer, CountryTree & countries, CountriesInfo & countriesInfo);
int64_t LoadCountriesFromFile(std::string const & path, CountryTree & countries, CountriesInfo & countriesInfo);
}  // namespace storage
