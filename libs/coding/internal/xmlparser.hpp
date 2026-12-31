#pragma once

#include "base/assert.hpp"
#include "base/logging.hpp"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif

#include <exception>
#include <memory>
#include <sstream>
#include <string>

#ifndef XML_STATIC
#define XML_STATIC
#endif
#include <expat.h>

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

/// Dispatcher's methods Push, Pop and AddAttr can conveniently take different parameters:
/// 1. char const * (no any overhead, is called by the Expat)
/// 2. std::string or std::string const & (temporary std::string is created from char const *)
/// 3. std::string_view (created from char const *)
///
/// Push can also take the attributes as the second parameter (char const * const *: name/value pairs,
/// null-terminated), to see the namespace declarations of an element before its name is handled.
///
/// CharData accepts std::string const & or std::string & to modify the data before consumption.
template <typename DispatcherT>
class XmlParser
{
public:
  explicit XmlParser(DispatcherT & dispatcher, bool enableCharHandler = false)
    : m_depth(0)
    , m_restrictDepth(static_cast<size_t>(-1))
    , m_dispatcher(dispatcher)
    , m_enableCharHandler(enableCharHandler)
    , m_parser(std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)>(XML_ParserCreate(nullptr /* encoding */),
                                                                            &XML_ParserFree))
  {
    CHECK(m_parser, ());
    OnPostCreate();
  }

  static void StartElementHandler(void * userData, XML_Char const * name, XML_Char const ** attrs)
  {
    CHECK(userData, (name));
    auto * xmlParser = static_cast<XmlParser *>(userData);
    xmlParser->CallHandler([&] { xmlParser->OnStartElement(name, attrs); });
  }

  static void EndElementHandler(void * userData, XML_Char const * name)
  {
    CHECK(userData, (name));
    auto * xmlParser = static_cast<XmlParser *>(userData);
    xmlParser->CallHandler([&] { xmlParser->OnEndElement(name); });
  }

  static void CharacterDataHandler(void * userData, XML_Char const * data, int length)
  {
    CHECK(userData, (data));
    auto * xmlParser = static_cast<XmlParser *>(userData);
    xmlParser->CallHandler([&] { xmlParser->OnCharacterData(data, length); });
  }

  void * GetBuffer(int len)
  {
    CHECK(m_parser, ());
    return XML_GetBuffer(m_parser.get(), len);
  }

  XML_Status ParseBuffer(int len, int isFinal)
  {
    CHECK(m_parser, ());
    auto const status = XML_ParseBuffer(m_parser.get(), len, isFinal);
    if (m_exception)
      std::rethrow_exception(m_exception);
    return status;
  }

  void OnPostCreate()
  {
    CHECK(m_parser, ());
    // Enable all the event routines we want
    XML_SetStartElementHandler(m_parser.get(), StartElementHandler);
    XML_SetEndElementHandler(m_parser.get(), EndElementHandler);
    if (m_enableCharHandler)
      XML_SetCharacterDataHandler(m_parser.get(), CharacterDataHandler);

    XML_SetUserData(m_parser.get(), static_cast<void *>(this));
  }

  using StringPtrT = XML_Char const *;

  // Start element handler
  void OnStartElement(StringPtrT name, StringPtrT * attrs)
  {
    CheckCharData();

    ++m_depth;
    if (m_depth >= m_restrictDepth)
      return;

    /// @todo Replace m_dispatcher.AddAttr with passing attrs into Push always.
    bool pushed;
    if constexpr (requires { m_dispatcher.Push(name, attrs); })
      pushed = m_dispatcher.Push(name, attrs);
    else
      pushed = m_dispatcher.Push(name);
    if (!pushed)
    {
      m_restrictDepth = m_depth;
      return;
    }

    for (size_t i = 0; attrs[2 * i]; ++i)
      m_dispatcher.AddAttr(attrs[2 * i], attrs[2 * i + 1]);
  }

  // End element handler
  void OnEndElement(StringPtrT name)
  {
    CheckCharData();

    --m_depth;
    if (m_depth >= m_restrictDepth)
      return;

    if (m_restrictDepth != size_t(-1))
      m_restrictDepth = static_cast<size_t>(-1);
    else
      m_dispatcher.Pop(name);
  }

  void OnCharacterData(XML_Char const * data, int length)
  {
    // The text of a skipped subtree is not for the dispatcher.
    if (m_depth >= m_restrictDepth)
      return;

    // Accumulate character data - it can be passed by parts
    // (when reading from fixed length buffer).
    m_charData.append(data, length);
  }

  XML_Error GetErrorCode() const { return XML_GetErrorCode(m_parser.get()); }

  std::string GetErrorMessage()
  {
    if (XML_GetErrorCode(m_parser.get()) == XML_ERROR_NONE)
      return {};

    std::stringstream s;
    s << "XML parse error at line " << XML_GetCurrentLineNumber64(m_parser.get()) << " and byte "
      << XML_GetCurrentByteIndex64(m_parser.get());
    return s.str();
  }

private:
  size_t m_depth;
  size_t m_restrictDepth;
  DispatcherT & m_dispatcher;

  std::string m_charData;
  bool m_enableCharHandler;
  std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> m_parser;
  std::exception_ptr m_exception;

  // Exceptions must not unwind through expat's C frames: with the default /EHsc MSVC assumes that
  // extern "C" functions never throw, and Release builds terminated instead of reaching the catch
  // around XML_ParseBuffer. Stop the parser instead and rethrow when XML_ParseBuffer returns.
  template <typename Fn>
  void CallHandler(Fn && fn)
  {
    // Expat may still report some events after XML_StopParser, e.g. the end of an empty element.
    if (m_exception)
      return;
    try
    {
      fn();
    }
    catch (...)
    {
      m_exception = std::current_exception();
      XML_StopParser(m_parser.get(), XML_FALSE);
    }
  }

  void CheckCharData()
  {
    if (m_enableCharHandler && !m_charData.empty())
    {
      m_dispatcher.CharData(m_charData);
      m_charData.clear();
    }
  }
};
