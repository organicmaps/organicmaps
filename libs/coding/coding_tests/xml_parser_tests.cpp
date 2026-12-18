#include "testing/testing.hpp"

#include "coding/parse_xml.hpp"
#include "coding/reader.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace
{
std::string const smokeXml = R"(
<root>
</root>
)";

std::string const longXml = R"(
<root>
  <ruler>
    <portrait>
      <anchor vertical="bottom" horizontal="left"/>
      <offset x="10"/>
    </portrait>
  </ruler>
  <compass>
    <portrait>
      <anchor vertical="center"/>
      <relative vertical="top"/>
    </portrait>
    <landscape>
      <relative vertical="top"/>
      <offset x="34" y="48"/>
    </landscape>
  </compass>
</root>
)";

class SmokeDispatcher
{
public:
  void CharData(std::string const &) {}
  void AddAttr(char const *, char const *) {}
  bool Push(std::string_view push)
  {
    TEST_EQUAL(push, "root", ());
    return true;
  }
  void Pop(std::string_view pop) { TEST_EQUAL(pop, "root", ()); }
};

class Dispatcher
{
public:
  using PairsOfStrings = std::vector<std::pair<std::string, std::string>>;
  using Strings = std::vector<std::string>;

  void CharData(std::string const & ch) {}

  void AddAttr(std::string key, std::string value) { m_addAttrs.emplace_back(std::move(key), std::move(value)); }

  bool Push(std::string push)
  {
    m_pushes.emplace_back(std::move(push));
    return true;
  }

  void Pop(std::string pop) { m_pops.emplace_back(std::move(pop)); }

  void TestAddAttrs(PairsOfStrings const & addAttrs) { TestEquality(m_addAttrs, addAttrs); }

  void TestPushes(Strings const & pushes) { TestEquality(m_pushes, pushes); }

  void TestPops(Strings const & pops) { TestEquality(m_pops, pops); }

private:
  template <typename F>
  void TestEquality(F const & f1, F const & f2)
  {
    TEST_EQUAL(f1.size(), f2.size(), ());
    for (size_t i = 0; i < f1.size(); ++i)
      TEST_EQUAL(f1[i], f2[i], (i));
  }

  PairsOfStrings m_addAttrs;
  Strings m_pushes;
  Strings m_pops;
};

class ThrowingDispatcher : public Dispatcher
{
public:
  bool Push(std::string push)
  {
    if (push == "throw")
      throw std::runtime_error(push);
    return Dispatcher::Push(std::move(push));
  }

  void Pop(std::string pop)
  {
    if (pop == "throwOnPop")
      throw std::runtime_error(pop);
    Dispatcher::Pop(std::move(pop));
  }
};

template <typename D>
void TestXML(std::string const & xmlStr, D & dispatcher)
{
  std::vector<uint8_t> xml(xmlStr.cbegin(), xmlStr.cend());
  MemReader reader(xml.data(), xml.size());
  ReaderSource<MemReader> source(reader);

  ParseXML(source, dispatcher);
}

UNIT_TEST(XmlParser_SmokeTest)
{
  Dispatcher d;
  TestXML(smokeXml, d);
  d.TestAddAttrs({});
  d.TestPushes({"root"});
  d.TestPops({"root"});
}

UNIT_TEST(XmlParser_LongTest)
{
  Dispatcher d;
  TestXML(longXml, d);
  d.TestAddAttrs({std::make_pair("vertical", "bottom"), std::make_pair("horizontal", "left"), std::make_pair("x", "10"),
                  std::make_pair("vertical", "center"), std::make_pair("vertical", "top"),
                  std::make_pair("vertical", "top"), std::make_pair("x", "34"), std::make_pair("y", "48")});
  d.TestPushes({"root", "ruler", "portrait", "anchor", "offset", "compass", "portrait", "anchor", "relative",
                "landscape", "relative", "offset"});
  d.TestPops({"anchor", "offset", "portrait", "ruler", "anchor", "relative", "portrait", "relative", "offset",
              "landscape", "compass", "root"});
}

// Parses xml until the dispatcher throws.
void TestThrowingXML(std::string const & xml, ThrowingDispatcher & d)
{
  MemReader reader(xml.data(), xml.size());
  ReaderSource<MemReader> source(reader);
  SequenceAdapter adapter(source);
  XMLSequenceParser parser(adapter, d);

  bool thrown = false;
  try
  {
    parser.Read();
  }
  catch (std::runtime_error const &)
  {
    thrown = true;
  }
  TEST(thrown, ());
}

UNIT_TEST(XmlParser_DispatcherExceptionOnPush)
{
  ThrowingDispatcher d;
  TestThrowingXML("<root><throw/><next/></root>", d);

  d.TestPushes({"root"});
  d.TestPops({});
}

UNIT_TEST(XmlParser_DispatcherExceptionOnPop)
{
  ThrowingDispatcher d;
  TestThrowingXML("<root><throwOnPop>text</throwOnPop><next/></root>", d);
  d.TestPushes({"root", "throwOnPop"});
  d.TestPops({});
}

class SkippingDispatcher
{
public:
  void CharData(std::string const & text) { m_text += text; }
  void AddAttr(char const *, char const *) {}
  bool Push(std::string_view tag) { return tag != "skip"; }
  void Pop(std::string_view) {}

  std::string m_text;
};

UNIT_TEST(XmlParser_SkippedSubtreeCharData)
{
  std::string const xml = "<root>a<skip>b<inner>c</inner>d</skip>e</root>";
  MemReader reader(xml.data(), xml.size());
  ReaderSource<MemReader> source(reader);

  SkippingDispatcher d;
  TEST(ParseXML(source, d, true /* useCharData */), ());
  TEST_EQUAL(d.m_text, "ae", ());
}

UNIT_TEST(XmlParser_EndOfInput)
{
  auto const testPops = [](std::string const & xml, Dispatcher::Strings const & pops)
  {
    MemReader reader(xml.data(), xml.size());
    ReaderSource<MemReader> source(reader);
    SequenceAdapter adapter(source);
    Dispatcher d;
    XMLSequenceParser parser(adapter, d);
    while (parser.Read())
      ;
    TEST(!parser.Read(), ());
    d.TestPops(pops);
  };

  // Expat defers a long token while the input is not final.
  std::string xml = "<root><a k=\"" + std::string(40000, 'x') + "\"/><b/></root>";
  testPops(xml, {"a", "b", "root"});

  // An exact multiple of the buffer size is finalized by an empty read.
  xml.append(3 * 16 * 1024 - xml.size(), '\n');
  testPops(xml, {"a", "b", "root"});

  // A document which is cut off is read up to its end.
  testPops("<root><a/>", {"a"});
  testPops("<root><a/><b k=\"", {"a"});
  testPops("<root><a><![CDATA[text", {});
}
}  // namespace
