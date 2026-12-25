#include "map/webdav_external_storage.hpp"

#include "kml/type_utils.hpp"

#include "platform/http_client.hpp"

#include "base/logging.hpp"
#include "base/string_utils.hpp"

#include <pugixml.hpp>

#include <cctype>
#include <cstdio>
#include <sstream>
#include <vector>

namespace storage_sync
{
namespace
{
constexpr double kHttpTimeoutSec = 15.0;

bool IsUnreservedUriChar(unsigned char c)
{
  return (std::isalnum(c) != 0) || c == '-' || c == '.' || c == '_' || c == '~';
}

std::string UrlEncodeSegment(std::string const & segment)
{
  std::string encoded;
  encoded.reserve(segment.size() * 3);
  char buf[4];
  for (unsigned char c : segment)
  {
    if (IsUnreservedUriChar(c))
    {
      encoded.push_back(static_cast<char>(c));
    }
    else
    {
      std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned int>(c));
      encoded.append(buf, 3);
    }
  }
  return encoded;
}

std::string UrlDecode(std::string const & input)
{
  std::string decoded;
  decoded.reserve(input.size());
  for (size_t i = 0; i < input.size(); ++i)
  {
    if (input[i] == '%' && i + 2 < input.size())
    {
      char hex[3] = {input[i + 1], input[i + 2], '\0'};
      char * endPtr = nullptr;
      long val = std::strtol(hex, &endPtr, 16);
      if (endPtr == hex + 2)
      {
        decoded.push_back(static_cast<char>(val));
        i += 2;
        continue;
      }
    }
    decoded.push_back(input[i]);
  }
  return decoded;
}

std::string TrimSlashes(std::string s)
{
  while (!s.empty() && s.front() == '/')
    s.erase(s.begin());
  while (!s.empty() && s.back() == '/')
    s.pop_back();
  return s;
}

std::vector<std::string> SplitPathSegments(std::string const & path)
{
  std::vector<std::string> segments;
  std::string current;
  for (char c : path)
  {
    if (c == '/')
    {
      if (!current.empty())
      {
        segments.push_back(std::move(current));
        current.clear();
      }
    }
    else
    {
      current.push_back(c);
    }
  }
  if (!current.empty())
    segments.push_back(std::move(current));
  return segments;
}

std::string ExtractUrlPath(std::string const & url)
{
  auto schemePos = url.find("://");
  size_t hostStart = (schemePos != std::string::npos) ? schemePos + 3 : 0;
  auto pathStart = url.find('/', hostStart);
  if (pathStart == std::string::npos)
    return "/";
  return url.substr(pathStart);
}

std::string StripTrailingSlash(std::string s)
{
  while (s.size() > 1 && s.back() == '/')
    s.pop_back();
  return s;
}

std::string LocalXmlTagName(char const * fullName)
{
  if (fullName == nullptr)
    return {};
  std::string name(fullName);
  auto colonPos = name.find(':');
  if (colonPos != std::string::npos)
    return strings::MakeLowerCase(name.substr(colonPos + 1));
  return strings::MakeLowerCase(name);
}

pugi::xml_node FindChildByLocalName(pugi::xml_node parent, std::string const & localName)
{
  for (pugi::xml_node child : parent.children())
    if (LocalXmlTagName(child.name()) == localName)
      return child;
  return pugi::xml_node();
}

std::string FormatHttpError(int code, std::string const & action)
{
  if (code == 401)
    return action + ": Authentication failed (HTTP 401)";
  if (code == 403)
    return action + ": Access denied (HTTP 403)";
  if (code == 404)
    return action + ": Not found (HTTP 404)";
  if (code < 0)
    return action + ": Network connection failed (" + std::to_string(code) + ")";
  return action + ": HTTP error " + std::to_string(code);
}
}  // namespace

WebDavExternalStorage::WebDavExternalStorage(StorageProfile profile) : m_profile(std::move(profile)) {}

std::string WebDavExternalStorage::EncodePathSegments(std::string const & rawPath) const
{
  auto segments = SplitPathSegments(rawPath);
  if (segments.empty())
    return {};

  std::string result;
  for (size_t i = 0; i < segments.size(); ++i)
  {
    if (i > 0)
      result.push_back('/');
    result += UrlEncodeSegment(segments[i]);
  }
  return result;
}

std::string WebDavExternalStorage::BuildBaseDirectoryUrl() const
{
  std::string rawHost = m_profile.host;
  strings::Trim(rawHost);

  std::string scheme = "https";
  std::string rest = rawHost;

  auto schemePos = rest.find("://");
  if (schemePos != std::string::npos)
  {
    scheme = strings::MakeLowerCase(rest.substr(0, schemePos));
    rest = rest.substr(schemePos + 3);
  }

  std::string authority;
  std::string hostBasePath;
  auto slashPos = rest.find('/');
  if (slashPos != std::string::npos)
  {
    authority = rest.substr(0, slashPos);
    hostBasePath = rest.substr(slashPos);
  }
  else
  {
    authority = rest;
  }

  // Add the port if it is not already included in the authority string and differs from the default port for the scheme
  bool hasExplicitPortInHost = false;
  if (!authority.empty() && authority.front() == '[')
  {
    auto closeBracket = authority.find(']');
    hasExplicitPortInHost = (closeBracket != std::string::npos && closeBracket + 1 < authority.size() &&
                             authority[closeBracket + 1] == ':');
  }
  else
  {
    hasExplicitPortInHost = (authority.find(':') != std::string::npos);
  }

  if (!hasExplicitPortInHost && m_profile.port > 0)
  {
    bool const isDefaultPort =
        (scheme == "http" && m_profile.port == 80) || (scheme == "https" && m_profile.port == 443);
    if (!isDefaultPort)
      authority += ":" + std::to_string(m_profile.port);
  }

  std::string url = scheme + "://" + authority;

  std::string trimmedHostPath = TrimSlashes(hostBasePath);
  if (!trimmedHostPath.empty())
    url += "/" + trimmedHostPath;

  std::string encodedRemotePath = EncodePathSegments(m_profile.remotePath);
  if (!encodedRemotePath.empty())
    url += "/" + encodedRemotePath;

  if (url.back() != '/')
    url.push_back('/');

  return url;
}

std::string WebDavExternalStorage::BuildItemUrl(std::string const & relativeOrFileName) const
{
  std::string base = m_baseDirUrl.empty() ? BuildBaseDirectoryUrl() : m_baseDirUrl;
  if (base.back() != '/')
    base.push_back('/');

  std::string encodedItem = EncodePathSegments(relativeOrFileName);
  return base + encodedItem;
}

StorageResult WebDavExternalStorage::EnsureDirectoryExists()
{
  static std::string const kPropfindDepth0Body =
      R"(<?xml version="1.0" encoding="utf-8"?><d:propfind xmlns:d="DAV:"><d:prop><d:resourcetype/></d:prop></d:propfind>)";

  auto checkDir = [&](std::string const & dirUrl, int & outCode) -> bool
  {
    platform::HttpClient client(dirUrl);
    client.SetUserAndPassword(m_profile.username, m_profile.password);
    client.SetBodyData(kPropfindDepth0Body, "application/xml; charset=utf-8", "PROPFIND");
    client.SetRawHeader("Depth", "0");
    client.SetFollowRedirects(true);
    client.SetTimeout(kHttpTimeoutSec);

    if (!client.RunHttpRequest())
    {
      outCode = client.ErrorCode();
      return false;
    }
    outCode = client.ErrorCode();
    return (outCode == 207 || (outCode >= 200 && outCode < 300));
  };

  int code = 0;
  if (checkDir(m_baseDirUrl, code))
    return StorageResult::Success();

  if (code == 401 || code == 403 || code < 0)
    return StorageResult::Error(FormatHttpError(code, "WebDAV connect"));

  // If the directory is not found (404 / 409), attempt to create the segments of remotePath using MKCOL
  if (code == 404 || code == 409)
  {
    std::string rawHost = m_profile.host;
    strings::Trim(rawHost);
    std::string scheme = "https";
    std::string rest = rawHost;
    auto schemePos = rest.find("://");
    if (schemePos != std::string::npos)
    {
      scheme = strings::MakeLowerCase(rest.substr(0, schemePos));
      rest = rest.substr(schemePos + 3);
    }
    std::string authority;
    std::string hostBasePath;
    auto slashPos = rest.find('/');
    if (slashPos != std::string::npos)
    {
      authority = rest.substr(0, slashPos);
      hostBasePath = rest.substr(slashPos);
    }
    else
    {
      authority = rest;
    }

    if (authority.find(':') == std::string::npos && m_profile.port > 0)
    {
      bool const isDefaultPort =
          (scheme == "http" && m_profile.port == 80) || (scheme == "https" && m_profile.port == 443);
      if (!isDefaultPort)
        authority += ":" + std::to_string(m_profile.port);
    }

    std::string currentUrl = scheme + "://" + authority;
    std::string trimmedHostPath = TrimSlashes(hostBasePath);
    if (!trimmedHostPath.empty())
      currentUrl += "/" + trimmedHostPath;

    for (auto const & seg : SplitPathSegments(m_profile.remotePath))
    {
      currentUrl += "/" + UrlEncodeSegment(seg);
      std::string dirUrl = currentUrl + "/";

      int segCode = 0;
      if (checkDir(dirUrl, segCode))
        continue;

      platform::HttpClient mkcolClient(dirUrl);
      mkcolClient.SetUserAndPassword(m_profile.username, m_profile.password);
      mkcolClient.SetHttpMethod("MKCOL");
      mkcolClient.SetFollowRedirects(true);
      mkcolClient.SetTimeout(kHttpTimeoutSec);

      if (!mkcolClient.RunHttpRequest())
        return StorageResult::Error(FormatHttpError(mkcolClient.ErrorCode(), "WebDAV MKCOL"));

      int const mkCode = mkcolClient.ErrorCode();
      if (mkCode != 201 && mkCode != 200 && mkCode != 204 && mkCode != 405)
        return StorageResult::Error(FormatHttpError(mkCode, "WebDAV MKCOL"));
    }

    if (checkDir(m_baseDirUrl, code))
      return StorageResult::Success();
  }

  return StorageResult::Error(FormatHttpError(code, "WebDAV directory check"));
}

StorageResult WebDavExternalStorage::Connect()
{
  if (m_profile.host.empty())
    return StorageResult::Error("WebDAV server URL is empty");

  m_baseDirUrl = BuildBaseDirectoryUrl();
  auto res = EnsureDirectoryExists();
  if (!res)
    return res;

  m_connected = true;
  return StorageResult::Success();
}

void WebDavExternalStorage::Disconnect()
{
  m_connected = false;
}

bool WebDavExternalStorage::IsConnected() const
{
  return m_connected;
}

StorageResult WebDavExternalStorage::TestConnection()
{
  auto res = Connect();
  if (res)
    Disconnect();
  return res;
}

StorageResult WebDavExternalStorage::IsStorageReadOnly(bool & outIsReadOnly)
{
  if (!m_connected)
    return StorageResult::Error("WebDAV is not connected");

  std::string const probeName = ".om_probe_" + kml::GenerateGuid();
  std::string const probeUrl = BuildItemUrl(probeName);

  platform::HttpClient putClient(probeUrl);
  putClient.SetUserAndPassword(m_profile.username, m_profile.password);
  putClient.SetBodyData(std::string("probe"), "application/octet-stream", "PUT");
  putClient.SetFollowRedirects(true);
  putClient.SetTimeout(kHttpTimeoutSec);

  if (!putClient.RunHttpRequest())
    return StorageResult::Error(FormatHttpError(putClient.ErrorCode(), "WebDAV write check"));

  int const putCode = putClient.ErrorCode();
  if (putCode == 403 || putCode == 405 || putCode == 409)
  {
    outIsReadOnly = true;
    return StorageResult::Success();
  }

  if (putCode < 200 || putCode >= 300)
    return StorageResult::Error(FormatHttpError(putCode, "WebDAV write check"));

  // Delete the test file
  platform::HttpClient delClient(probeUrl);
  delClient.SetUserAndPassword(m_profile.username, m_profile.password);
  delClient.SetHttpMethod("DELETE");
  delClient.SetFollowRedirects(true);
  delClient.SetTimeout(kHttpTimeoutSec);
  delClient.RunHttpRequest();

  outIsReadOnly = false;
  return StorageResult::Success();
}

StorageResult WebDavExternalStorage::IsFileReadOnly(std::string const & fileName, bool & outIsReadOnly)
{
  // In WebDAV, permissions for overwriting an individual file are determined by the permissions on the collection (directory)
  return IsStorageReadOnly(outIsReadOnly);
}

StorageResult WebDavExternalStorage::ListFiles(std::vector<std::string> & outFiles)
{
  outFiles.clear();
  if (!m_connected)
    return StorageResult::Error("WebDAV is not connected");

  static std::string const kPropfindDepth1Body =
      R"(<?xml version="1.0" encoding="utf-8"?>)"
      R"(<d:propfind xmlns:d="DAV:"><d:prop><d:resourcetype/><d:getcontentlength/></d:prop></d:propfind>)";

  platform::HttpClient client(m_baseDirUrl);
  client.SetUserAndPassword(m_profile.username, m_profile.password);
  client.SetBodyData(kPropfindDepth1Body, "application/xml; charset=utf-8", "PROPFIND");
  client.SetRawHeader("Depth", "1");
  client.SetFollowRedirects(true);
  client.SetTimeout(kHttpTimeoutSec);

  if (!client.RunHttpRequest())
    return StorageResult::Error(FormatHttpError(client.ErrorCode(), "WebDAV PROPFIND"));

  int const code = client.ErrorCode();
  if (code != 207 && (code < 200 || code >= 300))
    return StorageResult::Error(FormatHttpError(code, "WebDAV PROPFIND"));

  pugi::xml_document doc;
  pugi::xml_parse_result parseRes = doc.load_string(client.ServerResponse().c_str());
  if (!parseRes)
    return StorageResult::Error(std::string("WebDAV XML parse error: ") + parseRes.description());

  std::string const baseDecodedPath = StripTrailingSlash(UrlDecode(ExtractUrlPath(m_baseDirUrl)));

  pugi::xml_node multistatus = FindChildByLocalName(doc, "multistatus");
  if (!multistatus)
    return StorageResult::Error("WebDAV invalid PROPFIND response: missing multistatus");

  for (pugi::xml_node resp : multistatus.children())
  {
    if (LocalXmlTagName(resp.name()) != "response")
      continue;

    pugi::xml_node hrefNode = FindChildByLocalName(resp, "href");
    if (!hrefNode)
      continue;

    std::string rawHref = hrefNode.text().as_string();
    if (rawHref.empty())
      continue;

    std::string itemDecodedPath = StripTrailingSlash(UrlDecode(ExtractUrlPath(rawHref)));

    // Skip the root synchronization folder itself
    if (itemDecodedPath == baseDecodedPath)
      continue;

    // Check whether the element is a subfolder (<d:collection/>)
    bool isCollection = false;
    for (pugi::xml_node propstat : resp.children())
    {
      if (LocalXmlTagName(propstat.name()) != "propstat")
        continue;
      pugi::xml_node prop = FindChildByLocalName(propstat, "prop");
      if (!prop)
        continue;
      pugi::xml_node resType = FindChildByLocalName(prop, "resourcetype");
      if (resType && FindChildByLocalName(resType, "collection"))
      {
        isCollection = true;
        break;
      }
    }
    if (isCollection || rawHref.back() == '/')
      continue;

    auto lastSlash = itemDecodedPath.find_last_of('/');
    std::string fileName = (lastSlash != std::string::npos) ? itemDecodedPath.substr(lastSlash + 1) : itemDecodedPath;

    if (!fileName.empty())
      outFiles.push_back(std::move(fileName));
  }

  return StorageResult::Success();
}

StorageResult WebDavExternalStorage::FileExists(std::string const & fileName, bool & outExists)
{
  outExists = false;
  if (!m_connected)
    return StorageResult::Error("WebDAV is not connected");

  std::string const itemUrl = BuildItemUrl(fileName);

  platform::HttpClient client(itemUrl);
  client.SetUserAndPassword(m_profile.username, m_profile.password);
  client.SetHttpMethod("HEAD");
  client.SetFollowRedirects(true);
  client.SetTimeout(kHttpTimeoutSec);

  if (!client.RunHttpRequest())
    return StorageResult::Error(FormatHttpError(client.ErrorCode(), "WebDAV HEAD"));

  int const code = client.ErrorCode();
  if (code == 200 || code == 204 || code == 207)
  {
    outExists = true;
    return StorageResult::Success();
  }
  if (code == 404)
  {
    outExists = false;
    return StorageResult::Success();
  }

  return StorageResult::Error(FormatHttpError(code, "WebDAV HEAD"));
}

StorageResult WebDavExternalStorage::ReadFile(std::string const & fileName, std::string & outContent)
{
  outContent.clear();
  if (!m_connected)
    return StorageResult::Error("WebDAV is not connected");

  std::string const itemUrl = BuildItemUrl(fileName);

  platform::HttpClient client(itemUrl);
  client.SetUserAndPassword(m_profile.username, m_profile.password);
  client.SetHttpMethod("GET");
  client.SetFollowRedirects(true);
  client.SetTimeout(kHttpTimeoutSec);

  if (!client.RunHttpRequest())
    return StorageResult::Error(FormatHttpError(client.ErrorCode(), "WebDAV GET"));

  int const code = client.ErrorCode();
  if (code != 200)
    return StorageResult::Error(FormatHttpError(code, "WebDAV GET"));

  outContent = client.ServerResponse();
  return StorageResult::Success();
}

StorageResult WebDavExternalStorage::WriteFile(std::string const & fileName, std::string const & content)
{
  if (!m_connected)
    return StorageResult::Error("WebDAV is not connected");

  std::string const itemUrl = BuildItemUrl(fileName);

  platform::HttpClient client(itemUrl);
  client.SetUserAndPassword(m_profile.username, m_profile.password);
  client.SetBodyData(content, "application/octet-stream", "PUT");
  client.SetFollowRedirects(true);
  client.SetTimeout(kHttpTimeoutSec);

  if (!client.RunHttpRequest())
    return StorageResult::Error(FormatHttpError(client.ErrorCode(), "WebDAV PUT"));

  int const code = client.ErrorCode();
  if (code < 200 || code >= 300)
    return StorageResult::Error(FormatHttpError(code, "WebDAV PUT"));

  return StorageResult::Success();
}

StorageResult WebDavExternalStorage::DeleteFile(std::string const & fileName)
{
  if (!m_connected)
    return StorageResult::Error("WebDAV is not connected");

  std::string const itemUrl = BuildItemUrl(fileName);

  platform::HttpClient client(itemUrl);
  client.SetUserAndPassword(m_profile.username, m_profile.password);
  client.SetHttpMethod("DELETE");
  client.SetFollowRedirects(true);
  client.SetTimeout(kHttpTimeoutSec);

  if (!client.RunHttpRequest())
    return StorageResult::Error(FormatHttpError(client.ErrorCode(), "WebDAV DELETE"));

  int const code = client.ErrorCode();
  if (code == 404 || (code >= 200 && code < 300))
    return StorageResult::Success();

  return StorageResult::Error(FormatHttpError(code, "WebDAV DELETE"));
}
}  // namespace storage_sync
