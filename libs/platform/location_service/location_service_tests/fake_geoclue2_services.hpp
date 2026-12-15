#pragma once

#include "base/assert.hpp"

#include <gio/gio.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace location::test
{
char constexpr kXml[] = R"xml(
<node>
  <interface name="org.freedesktop.DBus.Properties">
    <method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
    <method name="GetAll"><arg type="s" direction="in"/><arg type="a{sv}" direction="out"/></method>
    <method name="Set"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="in"/></method>
  </interface>
  <interface name="org.freedesktop.GeoClue2.Manager">
    <method name="GetClient"><arg name="client" type="o" direction="out"/></method>
    <method name="CreateClient"><arg name="client" type="o" direction="out"/></method>
    <method name="DeleteClient"><arg name="client" type="o" direction="in"/></method>
    <property name="InUse" type="b" access="read"/>
    <property name="AvailableAccuracyLevel" type="u" access="read"/>
  </interface>
  <interface name="org.freedesktop.GeoClue2.Client">
    <method name="Start"/>
    <method name="Stop"/>
    <property name="Location" type="o" access="read"/>
    <property name="DistanceThreshold" type="u" access="readwrite"/>
    <property name="TimeThreshold" type="u" access="readwrite"/>
    <property name="DesktopId" type="s" access="readwrite"/>
    <property name="RequestedAccuracyLevel" type="u" access="readwrite"/>
    <property name="Active" type="b" access="read"/>
    <signal name="LocationUpdated"><arg name="old" type="o"/><arg name="new" type="o"/></signal>
  </interface>
  <interface name="org.freedesktop.GeoClue2.Location">
    <property name="Latitude" type="d" access="read"/>
    <property name="Longitude" type="d" access="read"/>
    <property name="Accuracy" type="d" access="read"/>
    <property name="Altitude" type="d" access="read"/>
    <property name="Speed" type="d" access="read"/>
    <property name="Heading" type="d" access="read"/>
    <property name="Description" type="s" access="read"/>
    <property name="Timestamp" type="(tt)" access="read"/>
  </interface>
  <interface name="org.freedesktop.portal.Location">
    <method name="CreateSession"><arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
    <method name="Start"><arg type="o" direction="in"/><arg type="s" direction="in"/>
      <arg type="a{sv}" direction="in"/><arg type="o" direction="out"/></method>
    <signal name="LocationUpdated"><arg type="o"/><arg type="a{sv}"/></signal>
    <property name="version" type="u" access="read"/>
  </interface>
  <interface name="org.freedesktop.portal.Session"><method name="Close"/></interface>
</node>)xml";

char constexpr kGeoClueName[] = "org.freedesktop.GeoClue2";
char constexpr kClientPathPrefix[] = "/org/freedesktop/GeoClue2/Client/";
// Location objects are shared by all clients.
char constexpr kLocationPath[] = "/org/freedesktop/GeoClue2/Location/1";
char constexpr kSecondLocationPath[] = "/org/freedesktop/GeoClue2/Location/2";
double constexpr kLatitude = 52.52;
double constexpr kLongitude = 13.40;
double constexpr kAccuracy = 10;

// Runs the default main context, which serves both the services and the tested code.
template <typename Pred>
bool RunUntil(Pred && pred, int timeoutMs = 5000)
{
  gint64 const deadline = g_get_monotonic_time() + timeoutMs * 1000LL;
  guint const tick = g_timeout_add(10, [](gpointer) -> gboolean { return G_SOURCE_CONTINUE; }, nullptr);
  while (!pred() && g_get_monotonic_time() < deadline)
    g_main_context_iteration(nullptr, TRUE);
  g_source_remove(tick);
  return pred();
}

inline void RunFor(int ms)
{
  gint64 const end = g_get_monotonic_time() + ms * 1000;
  RunUntil([end]() { return g_get_monotonic_time() >= end; });
}

// GeoClue and the location portal on a private bus that serves as both the system and the session bus.
// Client or portal session creation, Start, the client and location properties may be held to complete later,
// e.g. after the service has been stopped.
// Clients follow the GeoClue 2.7.2 manager: a new client has no location, GetClient reuses the caller's client,
// DeleteClient removes only a client of the caller, and a disconnected caller loses its clients and its
// pending client requests.
class FakeGeoClue2Services
{
public:
  FakeGeoClue2Services()
  {
    m_bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(m_bus);
    char const * address = g_test_dbus_get_bus_address(m_bus);
    CHECK(address, ("dbus-daemon is required"));
    g_setenv("DBUS_SYSTEM_BUS_ADDRESS", address, TRUE);
    // A real app keeps the session connection alive while portal sessions close.
    m_session = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    // Like an app, keep the shared system bus connection: GeoClue would keep its clients until the end.
    // Closing the test bus must not exit the process.
    m_system = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
    g_dbus_connection_set_exit_on_close(m_system, FALSE);

    m_conn =
        g_dbus_connection_new_for_address_sync(address,
                                               GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                                    G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
                                               nullptr, nullptr, nullptr);
    m_node = g_dbus_node_info_new_for_xml(kXml, nullptr);
    m_registrations.push_back(Register("/org/freedesktop/GeoClue2/Manager", "org.freedesktop.GeoClue2.Manager"));
    for (char const * path : {kLocationPath, kSecondLocationPath})
    {
      m_registrations.push_back(Register(path, "org.freedesktop.GeoClue2.Location"));
      // Override automatic Properties replies so GetAll can complete asynchronously.
      m_registrations.push_back(Register(path, "org.freedesktop.DBus.Properties"));
    }
    m_registrations.push_back(Register("/org/freedesktop/portal/desktop", "org.freedesktop.portal.Location"));
    m_nameOwnerChanged = g_dbus_connection_signal_subscribe(
        m_conn, "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged", "/org/freedesktop/DBus", nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, &FakeGeoClue2Services::OnNameOwnerChanged, this, nullptr);
    SetGeoClueAvailable(true);
    CallBus("RequestName", g_variant_new("(su)", "org.freedesktop.portal.Desktop", 4u /* DO_NOT_QUEUE */));
  }

  ~FakeGeoClue2Services()
  {
    Answer();
    g_dbus_connection_signal_unsubscribe(m_conn, m_nameOwnerChanged);
    DeleteClients([](std::string const &, Client const &) { return true; });
    for (guint id : m_registrations)
      g_dbus_connection_unregister_object(m_conn, id);
    g_dbus_node_info_unref(m_node);
    g_object_unref(m_conn);
    g_dbus_connection_close_sync(m_system, nullptr, nullptr);
    g_object_unref(m_system);
    g_dbus_connection_close_sync(m_session, nullptr, nullptr);
    g_object_unref(m_session);
    g_test_dbus_down(m_bus);
    g_object_unref(m_bus);
    g_unsetenv("DBUS_SYSTEM_BUS_ADDRESS");
  }

  void HoldClientCreation(bool hold) { m_holdClientCreation = hold; }

  // Answers the held calls, also those the caller has cancelled.
  void Answer()
  {
    m_holdClientCreation = false;
    m_holdLocation = false;
    m_holdClientProperties = false;
    for (auto * invocation : m_held)
      Reply(invocation);
    m_held.clear();
  }

  // Forgets the calls and the published values of the previous case.
  void Reset()
  {
    m_calls.clear();
    m_holdStart = false;
    m_holdLocation = false;
    m_holdClientProperties = false;
    m_delayStartNotifications = false;
    m_publishLocationDuringStart = false;
    m_deactivateOnStart = false;
    m_startError.clear();
    m_portalResponse = 0;
    m_fixAgeSec = 0;
    m_fixTime.reset();
    m_fixAccuracy = kAccuracy;
    m_fixAltitude = -G_MAXDOUBLE;
    m_fixSpeed = -1;
    m_fixHeading = -1;
    m_timeThresholdAtStart.reset();
  }

  size_t HeldCount() const { return m_held.size(); }
  // Clients that exist on the service, whether their caller still uses them or not.
  size_t ClientCount() const { return m_clients.size(); }
  std::vector<std::string> const & Calls() const { return m_calls; }
  int Count(std::string const & method) const { return static_cast<int>(std::ranges::count(m_calls, method)); }
  std::string const & DesktopId() const { return m_desktopId; }
  // The client's TimeThreshold when Client.Start was called.
  std::optional<guint> TimeThresholdAtStart() const { return m_timeThresholdAtStart; }

  void PublishPortalFix()
  {
    g_dbus_connection_emit_signal(m_conn, nullptr, "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Location",
                                  "LocationUpdated",
                                  g_variant_new("(o@a{sv})", m_portalSession.c_str(), LocationProperties()), nullptr);
  }

  void HoldLocation(bool hold) { m_holdLocation = hold; }
  void HoldClientProperties(bool hold) { m_holdClientProperties = hold; }
  void DelayStartNotifications(bool delay) { m_delayStartNotifications = delay; }
  void PublishLocationDuringStart(bool publish) { m_publishLocationDuringStart = publish; }

  // Updates the newest client, if any.
  void PublishFix(char const * path = kLocationPath)
  {
    if (m_clients.contains(m_newestClient))
      PublishFix(m_newestClient, path);
  }

  void SetFixAge(guint64 seconds) { m_fixAgeSec = seconds; }
  void SetFixTime(guint64 sec, guint64 usec) { m_fixTime = {sec, usec}; }
  void SetFixAccuracy(double accuracy) { m_fixAccuracy = accuracy; }
  void SetFixAltitude(double altitude) { m_fixAltitude = altitude; }
  void SetFixMotion(double speed, double heading)
  {
    m_fixSpeed = speed;
    m_fixHeading = heading;
  }

  // Updates the newest client, if any.
  void SetActive(bool active)
  {
    if (m_clients.contains(m_newestClient))
      SetActive(m_newestClient, active);
  }

  void HoldStart(bool hold) { m_holdStart = hold; }
  void DeactivateOnStart(bool deactivate) { m_deactivateOnStart = deactivate; }
  // A D-Bus error name for Client.Start, empty for success.
  void FailStart(std::string const & error) { m_startError = error; }
  // 0 is success, 1 is a user denial, 2 is another failure.
  void SetPortalResponse(guint response) { m_portalResponse = response; }

  void SetGeoClueAvailable(bool available)
  {
    if (available)
      CallBus("RequestName", g_variant_new("(su)", kGeoClueName, 4u /* DO_NOT_QUEUE */));
    else
      CallBus("ReleaseName", g_variant_new("(s)", kGeoClueName));
  }

private:
  struct Client
  {
    std::string m_sender;
    std::string m_location = "/";
    bool m_active = false;
    bool m_started = false;
    guint m_timeThreshold = 0;
    std::vector<guint> m_registrations;
  };

  void CallBus(char const * method, GVariant * args)
  {
    GVariant * reply =
        g_dbus_connection_call_sync(m_conn, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                    method, args, nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr);
    CHECK(reply, (method));
    g_variant_unref(reply);
  }

  guint Register(char const * path, char const * iface)
  {
    static GDBusInterfaceVTable const vtable = {&FakeGeoClue2Services::OnMethodCall,
                                                &FakeGeoClue2Services::OnGetProperty,
                                                &FakeGeoClue2Services::OnSetProperty,
                                                {}};
    return g_dbus_connection_register_object(m_conn, path, g_dbus_node_info_lookup_interface(m_node, iface), &vtable,
                                             this, nullptr, nullptr);
  }

  // Replies to GetClient or CreateClient.
  void AllocateClient(GDBusMethodInvocation * invocation)
  {
    std::string const sender = g_dbus_method_invocation_get_sender(invocation);
    // GeoClue fails a request of a caller that has disconnected while it waited for the agent.
    if (m_vanished.contains(sender))
    {
      g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.Disconnected",
                                                 "The caller has disconnected");
      return;
    }
    std::string path;
    if (g_str_equal(g_dbus_method_invocation_get_method_name(invocation), "GetClient"))
    {
      auto const it = std::ranges::find(m_clients, sender, [](auto const & c) { return c.second.m_sender; });
      if (it != m_clients.end())
        path = it->first;
    }
    if (path.empty())
    {
      path = kClientPathPrefix + std::to_string(++m_lastClientId);
      Client & client = m_clients[path];
      client.m_sender = sender;
      client.m_registrations = {Register(path.c_str(), "org.freedesktop.GeoClue2.Client"),
                                Register(path.c_str(), "org.freedesktop.DBus.Properties")};
      m_newestClient = path;
    }
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", path.c_str()));
  }

  // pred(path, client) selects the clients to delete.
  template <typename Pred>
  void DeleteClients(Pred && pred)
  {
    std::erase_if(m_clients, [&](auto const & entry)
    {
      if (!pred(entry.first, entry.second))
        return false;
      for (guint id : entry.second.m_registrations)
        g_dbus_connection_unregister_object(m_conn, id);
      return true;
    });
  }

  void PublishFix(std::string const & client, char const * location)
  {
    m_clients.at(client).m_location = location;
    g_dbus_connection_emit_signal(m_conn, nullptr, client.c_str(), "org.freedesktop.GeoClue2.Client", "LocationUpdated",
                                  g_variant_new("(oo)", "/", location), nullptr);
  }

  void SetActive(std::string const & path, bool active)
  {
    m_clients.at(path).m_active = active;
    GVariantBuilder changed;
    g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&changed, "{sv}", "Active", g_variant_new_boolean(active));
    g_dbus_connection_emit_signal(m_conn, nullptr, path.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
                                  g_variant_new("(sa{sv}as)", "org.freedesktop.GeoClue2.Client", &changed, nullptr),
                                  nullptr);
  }

  static void OnNameOwnerChanged(GDBusConnection *, char const *, char const *, char const *, char const *,
                                 GVariant * args, gpointer data)
  {
    auto * self = static_cast<FakeGeoClue2Services *>(data);
    char const * name = nullptr;
    char const * newOwner = nullptr;
    g_variant_get(args, "(&s&s&s)", &name, nullptr, &newOwner);
    if (name[0] != ':' || newOwner[0] != '\0')
      return;
    self->m_vanished.insert(name);
    self->DeleteClients([name](std::string const &, Client const & c) { return c.m_sender == name; });
  }

  GVariant * LocationProperties()
  {
    GVariantBuilder values;
    g_variant_builder_init(&values, G_VARIANT_TYPE_VARDICT);
    for (char const * prop :
         {"Latitude", "Longitude", "Accuracy", "Altitude", "Speed", "Heading", "Description", "Timestamp"})
      g_variant_builder_add(&values, "{sv}", prop,
                            OnGetProperty(nullptr, nullptr, nullptr, nullptr, prop, nullptr, this));
    return g_variant_builder_end(&values);
  }

  void Reply(GDBusMethodInvocation * invocation)
  {
    std::string const method = g_dbus_method_invocation_get_method_name(invocation);
    char const * path = g_dbus_method_invocation_get_object_path(invocation);
    bool const onClient = g_str_has_prefix(path, kClientPathPrefix);
    if (g_str_equal(g_dbus_method_invocation_get_interface_name(invocation), "org.freedesktop.portal.Location"))
      ReplyPortal(invocation);
    else if (onClient && !m_clients.contains(path))
    {
      // A held call to a client that has been deleted since.
      g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.UnknownObject",
                                                 "The client has been deleted");
    }
    else if (method == "Get")
    {
      char const * iface = nullptr;
      char const * prop = nullptr;
      g_variant_get(g_dbus_method_invocation_get_parameters(invocation), "(&s&s)", &iface, &prop);
      g_dbus_method_invocation_return_value(
          invocation, g_variant_new("(v)", OnGetProperty(nullptr, nullptr, path, iface, prop, nullptr, this)));
    }
    else if (method == "GetAll")
    {
      if (onClient)
      {
        GVariantBuilder values;
        g_variant_builder_init(&values, G_VARIANT_TYPE_VARDICT);
        for (char const * prop : {"Active", "Location"})
          g_variant_builder_add(&values, "{sv}", prop,
                                OnGetProperty(nullptr, nullptr, path, nullptr, prop, nullptr, this));
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(a{sv})", &values));
      }
      else
      {
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(@a{sv})", LocationProperties()));
      }
    }
    else if (method == "GetClient" || method == "CreateClient")
    {
      AllocateClient(invocation);
    }
    else
    {
      if (method == "DeleteClient")
      {
        char const * client = nullptr;
        g_variant_get(g_dbus_method_invocation_get_parameters(invocation), "(&o)", &client);
        char const * sender = g_dbus_method_invocation_get_sender(invocation);
        DeleteClients([&](std::string const & p, Client const & c) { return p == client && c.m_sender == sender; });
      }
      if (method == "Start")
      {
        m_clients.at(path).m_started = true;
        if (!m_deactivateOnStart)
        {
          if (m_delayStartNotifications)
            m_clients.at(path).m_active = true;
          else
            SetActive(path, true);
        }
        if (m_publishLocationDuringStart)
          PublishFix(path, kLocationPath);
      }
      if (method == "Stop")
        SetActive(path, false);
      g_dbus_method_invocation_return_value(invocation, nullptr);
    }
  }

  void ReplyPortal(GDBusMethodInvocation * invocation)
  {
    std::string const name = g_dbus_method_invocation_get_method_name(invocation);
    GVariant * options =
        g_variant_get_child_value(g_dbus_method_invocation_get_parameters(invocation), name == "CreateSession" ? 0 : 2);
    char const * token = nullptr;
    g_variant_lookup(options, name == "CreateSession" ? "session_handle_token" : "handle_token", "&s", &token);
    CHECK(token, ());
    // Returning a value frees the invocation.
    std::string const sender = g_dbus_method_invocation_get_sender(invocation);
    std::string caller = sender.substr(1);
    std::ranges::replace(caller, '.', '_');
    std::string const path = std::string("/org/freedesktop/portal/desktop/") +
                             (name == "CreateSession" ? "session/" : "request/") + caller + "/" + token;
    if (name == "CreateSession")
    {
      m_portalSession = path;
      m_registrations.push_back(Register(path.c_str(), "org.freedesktop.portal.Session"));
    }
    g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", path.c_str()));
    if (name == "Start")
    {
      g_dbus_connection_emit_signal(m_conn, sender.c_str(), path.c_str(), "org.freedesktop.portal.Request", "Response",
                                    g_variant_new("(ua{sv})", m_portalResponse, nullptr), nullptr);
    }
    g_variant_unref(options);
  }

  static void OnMethodCall(GDBusConnection *, char const *, char const * path, char const * iface, char const * method,
                           GVariant * args, GDBusMethodInvocation * invocation, gpointer data)
  {
    auto * self = static_cast<FakeGeoClue2Services *>(data);
    std::string const name = method;
    self->m_calls.push_back(name);
    if (g_str_equal(iface, "org.freedesktop.portal.Location"))
    {
      if ((name == "Start" && self->m_holdStart) || (name == "CreateSession" && self->m_holdClientCreation))
        self->m_held.push_back(invocation);
      else
        self->ReplyPortal(invocation);
      return;
    }
    if (name == "Set")
    {
      char const * prop = nullptr;
      GVariant * value = nullptr;
      g_variant_get(args, "(&s&sv)", nullptr, &prop, &value);
      if (g_str_equal(prop, "DesktopId"))
        self->m_desktopId = g_variant_get_string(value, nullptr);
      else if (g_str_equal(prop, "TimeThreshold"))
        self->m_clients.at(path).m_timeThreshold = g_variant_get_uint32(value);
      g_variant_unref(value);
    }
    auto const client = self->m_clients.find(path);
    if (name == "Start" && g_str_equal(iface, "org.freedesktop.GeoClue2.Client"))
      self->m_timeThresholdAtStart = client->second.m_timeThreshold;
    if (name == "Start" && !self->m_startError.empty())
    {
      g_dbus_method_invocation_return_dbus_error(invocation, self->m_startError.c_str(), "Failed by test");
      return;
    }
    bool const createsClient = name == "GetClient" || name == "CreateClient";
    bool const clientProperties = client != self->m_clients.end();
    if ((createsClient && self->m_holdClientCreation) || (name == "Start" && self->m_holdStart) ||
        (name == "GetAll" &&
         (clientProperties ? self->m_holdClientProperties && client->second.m_started : self->m_holdLocation)))
      self->m_held.push_back(invocation);
    else
      self->Reply(invocation);
  }

  static GVariant * OnGetProperty(GDBusConnection *, char const *, char const * path, char const *, char const * prop,
                                  GError **, gpointer data)
  {
    auto const * self = static_cast<FakeGeoClue2Services *>(data);
    std::string const name = prop;
    if (name == "Active")
      return g_variant_new_boolean(self->m_clients.at(path).m_active);
    if (name == "InUse")
      return g_variant_new_boolean(TRUE);
    if (name == "version")
      return g_variant_new_uint32(1);
    if (name == "AvailableAccuracyLevel")
      return g_variant_new_uint32(8);
    if (name == "TimeThreshold")
      return g_variant_new_uint32(self->m_clients.at(path).m_timeThreshold);
    if (name == "DistanceThreshold" || name == "RequestedAccuracyLevel")
      return g_variant_new_uint32(0);
    if (name == "DesktopId" || name == "Description")
      return g_variant_new_string("");
    if (name == "Location")
      return g_variant_new_object_path(self->m_clients.at(path).m_location.c_str());
    if (name == "Timestamp")
    {
      if (self->m_fixTime)
        return g_variant_new("(tt)", self->m_fixTime->first, self->m_fixTime->second);
      gint64 const now = g_get_real_time();
      return g_variant_new("(tt)", guint64(now / G_USEC_PER_SEC) - self->m_fixAgeSec, guint64(now % G_USEC_PER_SEC));
    }
    if (name == "Latitude")
      return g_variant_new_double(kLatitude);
    if (name == "Longitude")
      return g_variant_new_double(kLongitude);
    if (name == "Accuracy")
      return g_variant_new_double(self->m_fixAccuracy);
    if (name == "Altitude")
      return g_variant_new_double(self->m_fixAltitude);
    if (name == "Speed")
      return g_variant_new_double(self->m_fixSpeed);
    if (name == "Heading")
      return g_variant_new_double(self->m_fixHeading);
    CHECK(false, ("Unexpected property", name));
    return nullptr;
  }

  static gboolean OnSetProperty(GDBusConnection *, char const *, char const *, char const *, char const *, GVariant *,
                                GError **, gpointer)
  {
    return TRUE;
  }

  GTestDBus * m_bus = nullptr;
  GDBusConnection * m_system = nullptr;
  GDBusConnection * m_session = nullptr;
  GDBusConnection * m_conn = nullptr;
  GDBusNodeInfo * m_node = nullptr;
  std::vector<guint> m_registrations;
  guint m_nameOwnerChanged = 0;
  // By object path.
  std::map<std::string, Client> m_clients;
  guint m_lastClientId = 0;
  std::string m_newestClient;
  // Unique names of the callers that have disconnected.
  std::set<std::string> m_vanished;
  std::vector<GDBusMethodInvocation *> m_held;
  std::vector<std::string> m_calls;
  bool m_holdClientCreation = false;
  bool m_holdStart = false;
  bool m_holdLocation = false;
  bool m_holdClientProperties = false;
  bool m_delayStartNotifications = false;
  bool m_publishLocationDuringStart = false;
  bool m_deactivateOnStart = false;
  std::string m_startError;
  guint m_portalResponse = 0;
  guint64 m_fixAgeSec = 0;
  std::optional<std::pair<guint64, guint64>> m_fixTime;
  double m_fixAccuracy = kAccuracy;
  double m_fixAltitude = -G_MAXDOUBLE;
  double m_fixSpeed = -1;
  double m_fixHeading = -1;
  std::optional<guint> m_timeThresholdAtStart;
  std::string m_portalSession;
  std::string m_desktopId;
};
}  // namespace location::test
