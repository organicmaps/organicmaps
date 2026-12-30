#include "dev_sandbox/context_factory.hpp"
#include "dev_sandbox/glfw.hpp"
#include "dev_sandbox/imgui_renderer.hpp"

#include "map/framework.hpp"

#include "drape_frontend/visual_params.hpp"

#include "platform/platform.hpp"
#include "platform/preferred_languages.hpp"
#include "platform/settings.hpp"

#include "base/logging.hpp"
#include "base/math.hpp"

#include "std/target_os.hpp"

#if defined(OMIM_OS_LINUX)
#include "dev_sandbox/tests/graphics_smoke.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <clocale>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <gflags/gflags.h>

#include <imgui/backends/imgui_impl_glfw.h>
#include <imgui/imgui.h>

DEFINE_string(data_path, "", "Path to data directory.");
DEFINE_string(log_abort_level, base::ToString(base::GetDefaultLogAbortLevel()),
              "Log messages severity that causes termination.");
DEFINE_string(resources_path, "", "Path to resources directory.");
DEFINE_string(lang, "", "Preferred language override.");
#if defined(OMIM_OS_LINUX)
DEFINE_bool(smoke_test, false, "Render both APIs, exercise window transitions and exit (requires a display).");
#endif

namespace
{
bool ValidateLogAbortLevel(char const * flagname, std::string const & value)
{
  if (auto level = base::FromString(value); !level)
  {
    std::cerr << "Invalid value for --" << flagname << ": " << value << ", must be one of: ";
    auto const & names = base::GetLogLevelNames();
    for (size_t i = 0; i < names.size(); ++i)
    {
      if (i != 0)
        std::cerr << ", ";
      std::cerr << names[i];
    }
    std::cerr << '\n';
    return false;
  }
  return true;
}

bool const g_logAbortLevelDummy = gflags::RegisterFlagValidator(&FLAGS_log_abort_level, &ValidateLogAbortLevel);

void errorCallback(int error, char const * description)
{
  LOG(LERROR, ("GLFW (", error, "):", description));
}

struct WindowHandlers
{
  std::function<void(int w, int h)> onResize;
  std::function<void()> onIconify;
  std::function<void(double x, double y, int button, int action, int mods)> onMouseButton;
  std::function<void(double x, double y)> onMouseMove;
  std::function<void(double x, double y, double xOffset, double yOffset)> onScroll;
  std::function<void(float xscale, float yscale)> onContentScale;
} handlers;

df::Touch GetTouch(double x, double y)
{
  return df::Touch{.m_location = m2::PointF(static_cast<float>(x), static_cast<float>(y)), .m_id = 0};
}

df::Touch GetSymmetricalTouch(Framework & framework, df::Touch const & touch)
{
  m2::PointD const pixelCenter = framework.GetVisiblePixelCenter();
  m2::PointD const symmetricalLocation = pixelCenter + pixelCenter - m2::PointD(touch.m_location);

  df::Touch result;
  result.m_id = touch.m_id + 1;
  result.m_location = symmetricalLocation;

  return result;
}

df::TouchEvent GetTouchEvent(Framework & framework, double x, double y, int mods, df::TouchEvent::ETouchType type)
{
  df::TouchEvent event;
  event.SetTouchType(type);
  event.SetFirstTouch(GetTouch(x, y));
  if (mods & GLFW_MOD_SUPER)
    event.SetSecondTouch(GetSymmetricalTouch(framework, event.GetFirstTouch()));
  return event;
}

void FormatMapSize(uint64_t sizeInBytes, std::string & units, size_t & sizeToDownload)
{
  int const mbInBytes = 1024 * 1024;
  int const kbInBytes = 1024;
  if (sizeInBytes > mbInBytes)
  {
    sizeToDownload = (sizeInBytes + mbInBytes - 1) / mbInBytes;
    units = "MB";
  }
  else if (sizeInBytes > kbInBytes)
  {
    sizeToDownload = (sizeInBytes + kbInBytes - 1) / kbInBytes;
    units = "KB";
  }
  else
  {
    sizeToDownload = sizeInBytes;
    units = "B";
  }
}

std::string_view GetMyPositionText(location::EMyPositionMode mode)
{
  switch (mode)
  {
  case location::EMyPositionMode::PendingPosition: return "Pending";
  case location::EMyPositionMode::NotFollowNoPosition: return "No position";
  case location::EMyPositionMode::NotFollow: return "Not follow";
  case location::EMyPositionMode::Follow: return "Follow";
  case location::EMyPositionMode::FollowAndRotate: return "Follow and Rotate";
  }
  return "";
}

char const * ApiLabel(dp::ApiVersion api)
{
  switch (api)
  {
  case dp::ApiVersion::Metal: return "Metal";
  case dp::ApiVersion::Vulkan: return "Vulkan";
  case dp::ApiVersion::OpenGLES3: return "OpenGL";
  case dp::ApiVersion::Invalid: UNREACHABLE();
  }
  UNREACHABLE();
}

float MapScale(GLFWwindow * window)
{
  float x, y;
  glfwGetWindowContentScale(window, &x, &y);
  // A compositor may request a scale outside Drape's resource range.
  return std::clamp(std::max(x, y), 1.0f, static_cast<float>(df::kMaxVisualScale));
}

#if defined(OMIM_OS_LINUX)
class LinuxGuiThread : public base::TaskLoop
{
public:
  PushResult Push(Task && task) override
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_tasks.emplace_back(std::move(task));
    return {true, base::TaskLoop::kNoId};
  }

  PushResult Push(Task const & task) override { return Push(Task(task)); }

  void ExecuteTasks()
  {
    std::vector<Task> tasks;
    {
      std::lock_guard<std::mutex> lock(m_mutex);
      tasks.swap(m_tasks);
    }
    for (auto & task : tasks)
      task();
  }

private:
  std::vector<Task> m_tasks;
  std::mutex m_mutex;
};
#endif
}  // namespace

int main(int argc, char * argv[])
{
  // Settings and map coordinates use a decimal point.
  std::setlocale(LC_NUMERIC, "C");

  Platform & platform = GetPlatform();

  LOG(LINFO, ("Organic Maps: Developer Sandbox", platform.Version(), "detected CPU cores:", platform.CpuCores()));

  gflags::SetUsageMessage("Developer Sandbox.");
  gflags::SetVersionString(platform.Version());
  gflags::ParseCommandLineFlags(&argc, &argv, true);

  if (!FLAGS_lang.empty())
    languages::SetPreferredLanguageOverride(FLAGS_lang);

  if (!FLAGS_resources_path.empty())
    platform.SetResourceDir(FLAGS_resources_path);
  if (!FLAGS_data_path.empty())
    platform.SetWritableDirForTests(FLAGS_data_path);

  if (auto const logLevel = base::FromString(FLAGS_log_abort_level); logLevel)
    base::g_LogAbortLevel = *logLevel;
  else
    LOG(LCRITICAL, ("Invalid log level:", FLAGS_log_abort_level));

#if defined(OMIM_OS_LINUX)
  auto guiThread = std::make_unique<LinuxGuiThread>();
  auto guiThreadPtr = guiThread.get();
  platform.SetGuiThread(std::move(guiThread));
#endif

  glfwSetErrorCallback(errorCallback);
#if defined(OMIM_OS_LINUX)
  if (InitVulkan())
    glfwInitVulkanLoader(vkGetInstanceProcAddr);
#endif
  if (!glfwInit())
    return -1;

  std::vector<dp::ApiVersion> apis{
#if defined(OMIM_OS_MAC)
      dp::ApiVersion::Metal,
#endif
      dp::ApiVersion::Vulkan,
#if !defined(OMIM_OS_WINDOWS)
      dp::ApiVersion::OpenGLES3,
#endif
  };
  auto selectedApi = apis.front();
  SandboxWindow windowOwner(1280, 720);
  GLFWwindow * window = nullptr;
  int windowWidth, windowHeight, fbWidth, fbHeight;
  drape_ptr<dp::GraphicsContextFactory> contextFactory;
  auto ReadSize = [&]
  {
    glfwGetWindowSize(window, &windowWidth, &windowHeight);
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
  };
  auto OpenWindow = [&]
  {
    while (true)
    {
      windowOwner.Create(selectedApi);
      window = windowOwner.GetWindows().m_visible;
      ReadSize();
      // No renderer is running while GLFW probes the optional Vulkan driver.
      if (selectedApi == dp::ApiVersion::Vulkan)
        glfwSetErrorCallback([](int code, char const * message) { LOG(LWARNING, ("GLFW", code, message)); });
      contextFactory = CreateContextFactory(windowOwner.GetWindows(), selectedApi, m2::PointU(fbWidth, fbHeight));
      glfwSetErrorCallback(errorCallback);
      if (contextFactory)
        return true;

      windowOwner.Destroy();
      if (selectedApi != dp::ApiVersion::Vulkan || apis.size() == 1)
        return false;
#if defined(OMIM_OS_LINUX)
      if (FLAGS_smoke_test)
        return false;
#endif
      std::erase(apis, dp::ApiVersion::Vulkan);
      selectedApi = apis.front();
      LOG(LWARNING, ("Vulkan unavailable, using", selectedApi));
    }
  };
  if (!OpenWindow())
  {
    LOG(LWARNING, ("Cannot initialize", selectedApi));
    glfwTerminate();
    return 1;
  }
  float visualScale = MapScale(window);
#if !defined(OMIM_OS_LINUX)
  auto * monitor = glfwGetPrimaryMonitor();
  CHECK(monitor, ("No primary monitor"));
  glfwSetGamma(monitor, 1.0f);
#endif

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::GetIO().IniFilename = nullptr;
  ImGui::StyleColorsClassic();

  platform.SetupMeasurementSystem();

  bool outvalue;
  if (!settings::Get(settings::kDeveloperMode, outvalue))
    settings::Set(settings::kDeveloperMode, true);

  m2::AnyRectD viewport;
  Framework framework;
  framework.SetViewportListener([&](ScreenBase const & screen) { viewport = screen.GlobalRect(); });

  ImguiRenderer imguiRenderer;
#if defined(OMIM_OS_LINUX)
  auto const smoke =
      FLAGS_smoke_test ? std::make_unique<GraphicsSmokeTest>(framework, windowOwner, selectedApi) : nullptr;
#endif
  gui::Skin skin(gui::ResolveGuiSkinFile("default"), visualScale);
  bool enableDebugRectRendering = false;
  bool enableAntialiasing = false;
  int currentTileBackground = Framework::IsBackgroundTilesEnabled() && !Framework::GetBackgroundTilesURL().empty();
  auto const ApplyTileBackground = [&]
  {
    framework.GetDrapeEngine()->SetTileBackgroundMode(static_cast<dp::BackgroundMode>(currentTileBackground),
                                                      Framework::GetBackgroundTilesAreaOpacity() / 100.0f);
  };
#if defined(OMIM_OS_LINUX)
  enableDebugRectRendering = enableAntialiasing = FLAGS_smoke_test;
#endif
  auto CreateDrapeEngine = [&]
  {
    visualScale = MapScale(window);
    skin.SetVisualScale(visualScale);
    Framework::DrapeCreationParams params;
    params.m_apiVersion = selectedApi;
    params.m_visualScale = visualScale;
    params.m_surfaceWidth = fbWidth;
    params.m_surfaceHeight = fbHeight;
    skin.Resize(fbWidth, fbHeight);
    skin.ForEach([&](gui::EWidget widget, gui::Position const & pos) { params.m_widgetsInitInfo[widget] = pos; });
    params.m_widgetsInitInfo[gui::WIDGET_SCALE_FPS_LABEL] = gui::Position(dp::LeftTop);
    params.m_renderInjectionHandler = [&](ref_ptr<dp::GraphicsContext> context,
                                          ref_ptr<dp::TextureManager> textureManager,
                                          ref_ptr<gpu::ProgramManager> programManager, bool shutdown)
    {
      if (shutdown)
        imguiRenderer.Reset();
      else
        imguiRenderer.Render(context, textureManager, programManager);
    };
    framework.CreateDrapeEngine(make_ref(contextFactory), std::move(params));
#if defined(OMIM_OS_MAC)
    OnCreateDrapeEngine(window, selectedApi, make_ref(contextFactory));
#endif
    framework.SetRenderingEnabled();
    if (!viewport.GetLocalRect().IsEmptyInterior())
      framework.ShowRect(viewport, false);
    if (enableDebugRectRendering)
      framework.EnableDebugRectRendering(true);
    if (enableAntialiasing)
      framework.GetDrapeEngine()->SetAntialiasingEnabled(true);
    framework.MakeFrameActive();
  };

  auto DestroyDrapeEngine = [&]
  {
    framework.SetRenderingDisabled(true);
    framework.DestroyDrapeEngine();
    contextFactory.reset();
  };

  auto UpdatePresentAvailability = [&]
  {
    bool const available = fbWidth > 0 && fbHeight > 0 && !glfwGetWindowAttrib(window, GLFW_ICONIFIED);
    contextFactory->SetPresentAvailable(available);
    if (available)
      framework.MakeFrameActive();
  };
  handlers.onIconify = UpdatePresentAvailability;

  bool resizePending = false;
  bool scalePending = false;
  auto ApplyWindowChanges = [&]
  {
    if (!resizePending && !scalePending)
      return;
    resizePending = false;
    bool const refit = std::exchange(scalePending, false);
    ReadSize();
    if (refit)
    {
      auto const previous = visualScale;
      visualScale = MapScale(window);
      skin.SetVisualScale(visualScale);
      if (previous != visualScale)
        framework.UpdateVisualScale(visualScale);
    }
    UpdatePresentAvailability();
    if (fbWidth <= 0 || fbHeight <= 0)
      return;

#if defined(OMIM_OS_MAC)
    UpdateSize(make_ref(contextFactory), fbWidth, fbHeight);
#endif
    framework.OnSize(fbWidth, fbHeight);
    // Wayland reports the monitor scale after the replacement window's first frame.
    if (refit && !viewport.GetLocalRect().IsEmptyInterior())
      framework.ShowRect(viewport, false);
    skin.Resize(fbWidth, fbHeight);
    gui::TWidgetsLayoutInfo layout;
    skin.ForEach([&](gui::EWidget widget, gui::Position const & pos) { layout[widget] = pos.m_pixelPivot; });
    framework.SetWidgetLayout(std::move(layout));
  };

  // Cocoa and Win32 can run a modal live resize inside glfwPollEvents.
  // On Wayland, release the EGL lock before waiting for a renderer restart.
  handlers.onResize = [&](int, int)
  {
    resizePending = true;
#if !defined(OMIM_OS_LINUX)
    ApplyWindowChanges();
#endif
  };

  handlers.onContentScale = [&](float xscale, float)
  {
#if defined(OMIM_OS_MAC)
    UpdateContentScale(window, xscale);
#endif
    scalePending = true;
#if !defined(OMIM_OS_LINUX)
    ApplyWindowChanges();
#endif
  };

  auto ToFramebuffer = [&](double & x, double & y)
  {
    if (windowWidth <= 0 || windowHeight <= 0 || fbWidth <= 0 || fbHeight <= 0)
      return false;
    x *= static_cast<double>(fbWidth) / windowWidth;
    y *= static_cast<double>(fbHeight) / windowHeight;
    return true;
  };

  // Location handler
  std::optional<ms::LatLon> lastLatLon;
  bool bearingEnabled = false;
  float bearing = 0.0f;
  auto setUserLocation = [&]()
  {
    if (lastLatLon)
    {
      framework.OnLocationUpdate(location::GpsInfo{.m_source = location::EUser,
                                                   .m_timestamp = base::Timer::LocalTime(),
                                                   .m_latitude = lastLatLon->m_lat,
                                                   .m_longitude = lastLatLon->m_lon,
                                                   .m_horizontalAccuracy = 10,
                                                   .m_bearing = bearingEnabled ? bearing : -1.0f});
      if (bearingEnabled)
        framework.OnCompassUpdate(location::CompassInfo{.m_bearing = math::DegToRad(bearing)});
    }
  };

  // Download maps handler
  std::string downloadButtonLabel;
  std::string retryButtonLabel;
  std::string downloadStatusLabel;
  storage::CountryId lastCountry;
  auto const onCountryChanged = [&](storage::CountryId const & countryId)
  {
    downloadButtonLabel.clear();
    retryButtonLabel.clear();
    downloadStatusLabel.clear();

    lastCountry = countryId;
    if (!storage::IsCountryIdValid(countryId))
      return;

    auto const & storage = framework.GetStorage();
    storage::NodeAttrs attrs;
    storage.GetNodeAttrs(countryId, attrs);
    auto const status = attrs.m_status;
    auto const & countryName = countryId;

    if (status == storage::NodeStatus::NotDownloaded)
    {
      std::string units;
      size_t sizeToDownload = 0;
      FormatMapSize(attrs.m_downloadSize, units, sizeToDownload);
      std::stringstream str;
      str << "Download (" << countryName << ") " << sizeToDownload << units;
      downloadButtonLabel = str.str();
    }
    else if (status == storage::NodeStatus::InQueue)
    {
      std::stringstream str;
      str << countryName << " is waiting for downloading";
      downloadStatusLabel = str.str();
    }
    else if (status != storage::NodeStatus::Downloading && status != storage::NodeStatus::Applying &&
             status != storage::NodeStatus::OnDisk && status != storage::NodeStatus::OnDiskOutOfDate)
    {
      std::stringstream str;
      str << "Retry to download " << countryName;
      retryButtonLabel = str.str();
    }
  };
  framework.SetCurrentCountryChangedListener(onCountryChanged);

  framework.GetStorage().Subscribe(
      [&](storage::CountryId const & countryId)
  {
    // Storage also notifies the parents and the regions sharing terrain: refresh the current country only.
    if (countryId == lastCountry)
      onCountryChanged(countryId);
  }, [&](storage::CountryId const & countryId, storage::Progress const & progress)
  {
    auto const combined = progress.GetCombined();
    if (countryId != lastCountry || combined.m_bytesTotal == 0)
      return;

    auto const percent = combined.m_bytesDownloaded * 100 / combined.m_bytesTotal;
    std::stringstream str;
    str << "Downloading (" << countryId << ") " << percent << "%";
    downloadStatusLabel = str.str();
    framework.MakeFrameActive();
  });

  // Handle mouse buttons.
  bool touchActive = false;
  int touchMods = 0;
  bool setUpLocationByLeftClick = false;
  handlers.onMouseButton = [&](double x, double y, int button, int action, int mods)
  {
    if (ImGui::GetIO().WantCaptureMouse)
    {
      framework.MakeFrameActive();
      return;
    }

    if (!ToFramebuffer(x, y))
      return;
    lastLatLon = mercator::ToLatLon(framework.PtoG(m2::PointD(x, y)));

    if (setUpLocationByLeftClick)
    {
      setUserLocation();
      return;
    }

    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
    {
      framework.TouchEvent(GetTouchEvent(framework, x, y, mods, df::TouchEvent::TOUCH_DOWN));
      touchActive = true;
      touchMods = mods;
    }

    if (touchActive && action == GLFW_RELEASE)
    {
      framework.TouchEvent(GetTouchEvent(framework, x, y, 0, df::TouchEvent::TOUCH_UP));
      touchActive = false;
      touchMods = 0;
    }
  };

  // Handle mouse moving.
  handlers.onMouseMove = [&](double x, double y)
  {
    if (ImGui::GetIO().WantCaptureMouse)
      framework.MakeFrameActive();

    if (!ToFramebuffer(x, y))
      return;
    if (touchActive)
      framework.TouchEvent(GetTouchEvent(framework, x, y, touchMods, df::TouchEvent::TOUCH_MOVE));
  };

  // Handle scroll.
  handlers.onScroll = [&](double x, double y, double xOffset, double yOffset)
  {
    if (ImGui::GetIO().WantCaptureMouse)
    {
      framework.MakeFrameActive();
      return;
    }

    if (!ToFramebuffer(x, y))
      return;
    constexpr double kSensitivity = 0.01;
    double const factor = yOffset * kSensitivity;
    framework.Scale(exp(factor), m2::PointD(x, y), false);
  };

  auto imGuiUI = [&]()
  {
    ImGui::SetNextWindowPos(ImVec2(5, 20), ImGuiCond_Appearing);
    ImGui::Begin("Controls", nullptr, ImGuiWindowFlags_AlwaysAutoResize);

    // Drape controls
    if (ImGui::BeginCombo("API", ApiLabel(selectedApi)))
    {
      for (auto api : apis)
        if (ImGui::Selectable(ApiLabel(api), selectedApi == api))
          selectedApi = api;
      ImGui::EndCombo();
    }
    if (ImGui::Checkbox("Debug rect rendering", &enableDebugRectRendering))
      framework.EnableDebugRectRendering(enableDebugRectRendering);
    if (ImGui::Checkbox("Antialiasing", &enableAntialiasing))
      framework.GetDrapeEngine()->SetAntialiasingEnabled(enableAntialiasing);
    ImGui::NewLine();
    ImGui::Separator();
    ImGui::NewLine();

    // Map controls
    if (ImGui::Button("Scale +"))
      framework.Scale(Framework::SCALE_MAG, true);
    ImGui::SameLine();
    if (ImGui::Button("Scale -"))
      framework.Scale(Framework::SCALE_MIN, true);
    ImGui::Checkbox("Set up location by left click", &setUpLocationByLeftClick);
    if (setUpLocationByLeftClick)
    {
      if (ImGui::Checkbox("Bearing", &bearingEnabled))
        setUserLocation();
      ImGui::SameLine();
      if (ImGui::SliderFloat(" ", &bearing, 0.0f, 360.0f, "%.1f"))
        setUserLocation();
    }
    ImGui::Text("My position mode: %s", GetMyPositionText(framework.GetMyPositionMode()).data());
    if (ImGui::Button("Next Position Mode"))
      framework.SwitchMyPositionNextMode();
    ImGui::NewLine();
    ImGui::Separator();
    ImGui::NewLine();

    // No downloading on Linux at the moment, need to implement http_thread without Qt.
#if !defined(OMIM_OS_LINUX)
    // Download controls
    if (!downloadButtonLabel.empty())
    {
      if (ImGui::Button(downloadButtonLabel.c_str()))
        framework.GetStorage().DownloadNode(lastCountry);
    }
    if (!retryButtonLabel.empty())
    {
      if (ImGui::Button(retryButtonLabel.c_str()))
        framework.GetStorage().RetryDownloadNode(lastCountry);
    }
    if (!downloadStatusLabel.empty())
      ImGui::Text("%s", downloadStatusLabel.c_str());
    if (!downloadButtonLabel.empty() || !retryButtonLabel.empty() || !downloadStatusLabel.empty())
    {
      ImGui::NewLine();
      ImGui::Separator();
      ImGui::NewLine();
    }
#endif

    char const * tileBackgroundLabels[] = {"Default", "Satellite"};
    if (ImGui::Combo("Tile Background", &currentTileBackground, tileBackgroundLabels,
                     IM_ARRAYSIZE(tileBackgroundLabels)))
      ApplyTileBackground();
    ImGui::NewLine();
    ImGui::Separator();
    ImGui::NewLine();

    ImGui::End();
  };

  auto AttachWindow = [&]
  {
    glfwSetFramebufferSizeCallback(window, [](GLFWwindow *, int w, int h) { handlers.onResize(w, h); });
    glfwSetWindowIconifyCallback(window, [](GLFWwindow *, int) { handlers.onIconify(); });
    glfwSetWindowContentScaleCallback(
        window, [](GLFWwindow *, float xscale, float yscale) { handlers.onContentScale(xscale, yscale); });
    glfwSetMouseButtonCallback(window, [](GLFWwindow * wnd, int button, int action, int mods)
    {
      double x, y;
      glfwGetCursorPos(wnd, &x, &y);
      handlers.onMouseButton(x, y, button, action, mods);
    });
    glfwSetCursorPosCallback(window, [](GLFWwindow *, double x, double y) { handlers.onMouseMove(x, y); });
    glfwSetScrollCallback(window, [](GLFWwindow * wnd, double xoffset, double yoffset)
    {
      double x, y;
      glfwGetCursorPos(wnd, &x, &y);
      handlers.onScroll(x, y, xoffset, yoffset);
    });
    CHECK(ImGui_ImplGlfw_InitForOther(window, true), ("Failed to initialize ImGui GLFW backend"));
    CreateDrapeEngine();
  };
  AttachWindow();

  while (!glfwWindowShouldClose(window))
  {
    windowOwner.PollEvents();
#if defined(OMIM_OS_LINUX)
    guiThreadPtr->ExecuteTasks();
    ApplyWindowChanges();
#endif
    ImGui_ImplGlfw_NewFrame();
    imguiRenderer.Update(imGuiUI);
#if defined(OMIM_OS_LINUX)
    if (smoke)
      smoke->Advance();
#endif
    // GLFW callbacks and ImGui must finish using the old window before replacement.
    if (selectedApi != framework.GetDrapeEngine()->GetApiVersion())
    {
      touchActive = false;
      touchMods = 0;
      DestroyDrapeEngine();
      ImGui_ImplGlfw_Shutdown();
      windowOwner.Destroy();
      if (!OpenWindow())
      {
        ImGui::DestroyContext();
        glfwTerminate();
        return 1;
      }
      AttachWindow();
      ApplyTileBackground();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1000 / 30));
  }

#if defined(OMIM_OS_LINUX)
  if (smoke)
    CHECK(smoke->Finished(), ("Sandbox closed before completing the graphics smoke test"));
#endif
  framework.EnterBackground();
  DestroyDrapeEngine();

  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();

  windowOwner.Destroy();
#if defined(OMIM_OS_LINUX)
  if (FLAGS_smoke_test)
    LOG(LINFO, ("Sandbox graphics smoke test passed"));
#endif
  glfwTerminate();
  return 0;
}
