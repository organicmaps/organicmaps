#pragma once

#include "coding/internal/xmlparser.hpp"

#include "base/assert.hpp"
#include "base/exception.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>

DECLARE_EXCEPTION(XmlParseError, RootException);

template <typename Sequence, typename XMLDispatcher>
class XMLSequenceParser
{
public:
  XMLSequenceParser(Sequence & source, XMLDispatcher & dispatcher, bool useCharData = false)
    : m_res(0)
    , m_numRead(0)
    , m_source(source)
    , m_parser(dispatcher, useCharData)
  {}

  bool Read()
  {
    if (m_finished)
      return false;

    char * buffer = static_cast<char *>(m_parser.GetBuffer(kBufferSize));
    ASSERT(buffer, ());

    m_numRead = m_source.Read(buffer, kBufferSize);
    // Expat defers a long token until enough input comes, so the last buffer must be final.
    m_finished = m_numRead < kBufferSize;
    if (m_parser.ParseBuffer(static_cast<uint32_t>(m_numRead), m_finished) == XML_STATUS_ERROR &&
        !(m_finished && IsCutOff(m_parser.GetErrorCode())))
      MYTHROW(XmlParseError, (m_parser.GetErrorMessage()));

    m_res += m_numRead;
    return !m_finished;
  }

private:
  // A document which is cut off, like a GPX log of a killed app, is still read up to its end.
  static bool IsCutOff(XML_Error error)
  {
    return error == XML_ERROR_NO_ELEMENTS || error == XML_ERROR_UNCLOSED_TOKEN || error == XML_ERROR_PARTIAL_CHAR ||
           error == XML_ERROR_UNCLOSED_CDATA_SECTION;
  }

  uint32_t static const kBufferSize = 16 * 1024;

  uint64_t m_res = 0;
  uint64_t m_numRead = 0;
  bool m_finished = false;
  Sequence & m_source;
  XmlParser<XMLDispatcher> m_parser;
};

template <class Source>
class SequenceAdapter
{
public:
  SequenceAdapter(Source & source) : m_source(source) {}

  uint64_t Read(void * p, uint64_t size)
  {
    size_t const correctSize = static_cast<size_t>(std::min(size, m_source.Size()));
    m_source.Read(p, correctSize);
    return correctSize;
  }

private:
  Source & m_source;
};

template <typename XMLDispatcher, typename Source>
bool ParseXML(Source & source, XMLDispatcher & dispatcher, bool useCharData = false)
{
  SequenceAdapter<Source> adapter(source);
  XMLSequenceParser<decltype(adapter), XMLDispatcher> parser(adapter, dispatcher, useCharData);
  try
  {
    while (parser.Read()) /* empty */
      ;
  }
  catch (std::exception const & e)
  {
    LOG(LWARNING, (e.what()));
    return false;
  }

  return true;
}
