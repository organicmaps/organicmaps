#include "qt/mainwindow.hpp"
#include "qt/about.hpp"
#include "qt/bookmark_dialog.hpp"
#include "qt/draw_widget.hpp"
#include "qt/mwms_borders_selection.hpp"
#include "qt/osm_auth_dialog.hpp"
#include "qt/place_page_dialog_developer.hpp"
#include "qt/place_page_dialog_user.hpp"
#include "qt/popup_menu_holder.hpp"
#include "qt/preferences_dialog.hpp"
#include "qt/qt_common/helpers.hpp"
#include "qt/qt_common/scale_slider.hpp"
#include "qt/qt_common/translations.hpp"
#include "qt/routing_settings_dialog.hpp"
#include "qt/screenshoter.hpp"
#include "qt/search_panel.hpp"

#include "map/framework.hpp"
#include "map/place_page_info.hpp"

#include "platform/platform.hpp"
#include "platform/settings.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"

#include <functional>
#include <string>

#include "std/target_os.hpp"

#ifdef BUILD_DESIGNER
#include "build_style/build_common.h"
#include "build_style/build_phone_pack.h"
#include "build_style/build_statistics.h"
#include "build_style/build_style.h"
#include "build_style/run_tests.h"

#include "drape_frontend/debug_rect_renderer.hpp"

#include <QtWidgets/QFileDialog>
#include <QtWidgets/QMessageBox>
#endif  // BUILD_DESIGNER

#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QLocale>
#include <QtGui/QCloseEvent>
#include <QtWidgets/QDockWidget>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QToolBar>

#ifdef OMIM_OS_WINDOWS
#include "std/windows.hpp"
#define IDM_ABOUT_DIALOG       1001
#define IDM_PREFERENCES_DIALOG 1002
#endif

#ifndef NO_DOWNLOADER
#include "qt/info_dialog.hpp"
#include "qt/update_dialog.hpp"
#endif  // NO_DOWNLOADER

namespace qt
{
namespace
{
template <class T>
T * CreateBlackControl(QString const & name)
{
  T * p = new T(name);
  p->setStyleSheet("color: black;");
  return p;
}

}  // namespace

// Defined in osm_auth_dialog.cpp.
extern char const * kOauthTokenSetting;

MainWindow::MainWindow(Framework & framework, std::unique_ptr<ScreenshotParams> && screenshotParams,
                       QRect const & screenGeometry, QLocale const & dataSizeLocale
#ifdef BUILD_DESIGNER
                       ,
                       QString const & mapcssFilePath
#endif
                       )
  : m_locationService(CreateDesktopLocationService(*this))
  , m_screenshotMode(screenshotParams != nullptr)
  , m_dataSizeLocale(dataSizeLocale)
#ifdef BUILD_DESIGNER
  , m_mapcssFilePath(mapcssFilePath)
#endif
{
  setGeometry(screenGeometry);

  if (m_screenshotMode)
  {
    screenshotParams->m_statusChangedFn = [this](std::string const & state, bool finished)
    {
      statusBar()->showMessage(QString::fromStdString(state));
      if (finished)
        QCoreApplication::quit();
    };
  }

  int const width = m_screenshotMode ? static_cast<int>(screenshotParams->m_width) : 0;
  int const height = m_screenshotMode ? static_cast<int>(screenshotParams->m_height) : 0;
  m_pDrawWidget = new DrawWidget(framework, std::move(screenshotParams), this);

  setCentralWidget(m_pDrawWidget);

  if (m_screenshotMode)
  {
    m_pDrawWidget->setFixedSize(width, height);
    setFixedSize(width, height + statusBar()->height());
  }
  else
  {
    // Don't take space from the map while there is no message.
    statusBar()->hide();
    connect(statusBar(), &QStatusBar::messageChanged, statusBar(),
            [this](QString const & message) { statusBar()->setVisible(!message.isEmpty()); });
  }

  connect(m_pDrawWidget, SIGNAL(BeforeEngineCreation()), this, SLOT(OnBeforeEngineCreation()));

  CreateCountryStatusControls();
  CreateNavigationBar();
  CreateSearchBarAndPanel();
  CreatePlacePagePanel();

  QString caption = QCoreApplication::applicationName();

#ifdef BUILD_DESIGNER
  if (!m_mapcssFilePath.isEmpty())
    caption += QString(" - ") + m_mapcssFilePath;
#endif

  setWindowTitle(caption);
  setWindowIcon(QIcon(":/ui/logo.png"));

#ifndef OMIM_OS_WINDOWS
  QMenu * helpMenu = new QMenu(Tr("help"), this);
  helpMenu->addAction(Tr("login_osm"), QKeySequence(Qt::CTRL | Qt::Key_O), this, SLOT(OnLoginMenuItem()));
  helpMenu->addAction(Tr("upload_edits"), QKeySequence(Qt::CTRL | Qt::Key_U), this, SLOT(OnUploadEditsMenuItem()));
  helpMenu->addAction(Tr("settings"), QKeySequence(Qt::CTRL | Qt::Key_P), this, SLOT(OnPreferences()))
      ->setMenuRole(QAction::PreferencesRole);
  helpMenu->addAction(Tr("about_menu_title"), QKeySequence(Qt::Key_F1), this, SLOT(OnAbout()))
      ->setMenuRole(QAction::AboutRole);
  helpMenu->addAction(Tr("app_exit"), QKeySequence(Qt::CTRL | Qt::Key_Q), this, SLOT(close()));
  menuBar()->addMenu(helpMenu);
#else
  {
    // create items in the system menu
    HMENU menu = ::GetSystemMenu((HWND)winId(), FALSE);
    MENUITEMINFOW item;
    item.cbSize = sizeof(MENUITEMINFOW);
    item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STRING;
    item.fType = MFT_STRING;
    item.wID = IDM_PREFERENCES_DIALOG;
    std::wstring prefsStr = Tr("settings").toStdWString();
    item.dwTypeData = prefsStr.data();
    item.cch = static_cast<UINT>(prefsStr.size());
    ::InsertMenuItemW(menu, ::GetMenuItemCount(menu) - 1, TRUE, &item);
    item.wID = IDM_ABOUT_DIALOG;
    std::wstring aboutStr = Tr("about_menu_title").toStdWString();
    item.dwTypeData = aboutStr.data();
    item.cch = static_cast<UINT>(aboutStr.size());
    ::InsertMenuItemW(menu, ::GetMenuItemCount(menu) - 1, TRUE, &item);
    item.fType = MFT_SEPARATOR;
    ::InsertMenuItemW(menu, ::GetMenuItemCount(menu) - 1, TRUE, &item);
  }
#endif

  // Always show on full screen.
  showMaximized();

#ifndef NO_DOWNLOADER
  // Show intro dialog if necessary
  bool bShow = true;
  std::string const showWelcome = "ShowWelcome";
  settings::TryGet(showWelcome, bShow);

  if (bShow)
  {
    bool bShowUpdateDialog = true;

    std::string text;
    try
    {
      ReaderPtr<Reader> reader = GetPlatform().GetReader("welcome.html");
      reader.ReadAsString(text);
    }
    catch (...)
    {}

    if (!text.empty())
    {
      InfoDialog welcomeDlg(Tr("welcome_to_app").arg(caption), text.c_str(), this, QStringList(Tr("download_maps")));
      if (welcomeDlg.exec() == QDialog::Rejected)
        bShowUpdateDialog = false;
    }
    settings::Set("ShowWelcome", false);

    if (bShowUpdateDialog)
      ShowUpdateDialog();
  }
#endif  // NO_DOWNLOADER

  m_pDrawWidget->UpdateAfterSettingsChanged();

  RoutingSettings::LoadSession(m_pDrawWidget->GetFramework());
}

#if defined(OMIM_OS_WINDOWS)
bool MainWindow::nativeEvent(QByteArray const & eventType, void * message, qintptr * result)
{
  MSG * msg = static_cast<MSG *>(message);
  if (msg->message == WM_SYSCOMMAND)
  {
    switch (msg->wParam)
    {
    case IDM_PREFERENCES_DIALOG:
      OnPreferences();
      *result = 0;
      return true;
    case IDM_ABOUT_DIALOG:
      OnAbout();
      *result = 0;
      return true;
    }
  }
  return QMainWindow::nativeEvent(eventType, message, result);
}
#endif

void MainWindow::LocationStateModeChanged(location::EMyPositionMode mode)
{
  if (mode == location::PendingPosition)
  {
#ifdef OMIM_OS_LINUX
    // GeoClue callbacks need the GLib main context, which only Qt's GLib event dispatcher runs.
    if (!QAbstractEventDispatcher::instance()->inherits("QEventDispatcherGlib"))
    {
      OnLocationError(location::ENotSupported);
      return;
    }
#endif
    m_locationService->Start();
    m_pMyPositionAction->setIcon(QIcon(":/navig64/location-search.png"));
    m_pMyPositionAction->setToolTip(Tr("looking_for_position"));
    return;
  }

  m_pMyPositionAction->setIcon(QIcon(":/navig64/location.png"));
  m_pMyPositionAction->setToolTip(Tr("core_my_position"));
}

void MainWindow::CreateNavigationBar()
{
  QToolBar * pToolBar = new QToolBar(Tr("prefs_group_route"), this);
  pToolBar->setOrientation(Qt::Vertical);
  pToolBar->setIconSize(QSize(32, 32));
  {
    m_pDrawWidget->BindHotkeys(*this);

    // Add navigation hot keys.
    qt::common::Hotkey const hotkeys[] = {{Qt::Key_A, SLOT(ShowAll())},
                                          // Use CMD+n (New Item hotkey) to activate Create Feature mode.
                                          {Qt::Key_Escape, SLOT(ChoosePositionModeDisable())}};

    for (auto const & hotkey : hotkeys)
    {
      QAction * pAct = new QAction(this);
      pAct->setShortcut(QKeySequence(hotkey.m_key));
      connect(pAct, SIGNAL(triggered()), m_pDrawWidget, hotkey.m_slot);
      addAction(pAct);
    }
  }

  {
    m_layers = new PopupMenuHolder(this);

    /// @todo Uncomment when we will integrate a traffic provider.
    // m_layers->addAction(QIcon(":/navig64/traffic.png"), Tr("button_layer_traffic"),
    //                     std::bind(&MainWindow::OnLayerEnabled, this, TRAFFIC), true);
    // m_layers->setChecked(TRAFFIC, Framework::LoadTrafficEnabled());

    m_layers->addAction(QIcon(":/navig64/subway.png"), Tr("button_layer_subway"),
                        std::bind(&MainWindow::OnLayerEnabled, this, TRANSIT), true);
    m_layers->setChecked(TRANSIT, Framework::LoadTransitSchemeEnabled());

    m_layers->addAction(QIcon(":/navig64/isolines.png"), Tr("button_layer_terrain"),
                        std::bind(&MainWindow::OnLayerEnabled, this, ISOLINES), true);
    m_layers->setChecked(ISOLINES, Framework::LoadIsolinesEnabled());
    // TODO(AB): Are icons drawable? Fix and make different icons for different layers.
    m_layers->addAction(QIcon(":/navig64/isolines.png"), Tr("button_layer_outdoor"),
                        std::bind(&MainWindow::OnLayerEnabled, this, OUTDOORS), true);
    m_layers->setChecked(OUTDOORS, Framework::LoadOutdoorsEnabled());

    m_layers->addAction(QIcon(":/navig64/isolines.png"), Tr("button_layer_hiking"),
                        std::bind(&MainWindow::OnLayerEnabled, this, HIKING), true);
    m_layers->setChecked(HIKING, Framework::IsHikingEnabled());

    m_layers->addAction(QIcon(":/navig64/isolines.png"), Tr("button_layer_cycling"),
                        std::bind(&MainWindow::OnLayerEnabled, this, CYCLING), true);
    m_layers->setChecked(CYCLING, Framework::IsCyclingEnabled());

    pToolBar->addWidget(m_layers->create());
    m_layers->setMainIcon(QIcon(":/navig64/layers.png"));

    pToolBar->addSeparator();

    pToolBar->addAction(QIcon(":/navig64/bookmark.png"), Tr("bookmarks_mouse_shortcuts_tooltip"), this,
                        SLOT(OnBookmarksAction()));
    pToolBar->addSeparator();

#ifndef BUILD_DESIGNER
    m_routing = new PopupMenuHolder(this);

    // The order should be the same as in "enum class RouteMarkType".
    m_routing->addAction(QIcon(":/navig64/point-start.png"), Tr("choose_start_location"),
                         std::bind(&MainWindow::OnRoutePointSelected, this, RouteMarkType::Start), false);
    m_routing->addAction(QIcon(":/navig64/point-intermediate.png"), Tr("intermediate_point"),
                         std::bind(&MainWindow::OnRoutePointSelected, this, RouteMarkType::Intermediate), false);
    m_routing->addAction(QIcon(":/navig64/point-finish.png"), Tr("choose_destination"),
                         std::bind(&MainWindow::OnRoutePointSelected, this, RouteMarkType::Finish), false);

    QToolButton * toolBtn = m_routing->create();
    toolBtn->setToolTip(Tr("route_point_mouse_shortcut_tooltip"));
    pToolBar->addWidget(toolBtn);
    m_routing->setCurrent(m_pDrawWidget->GetRoutePointAddMode());

    QAction * act =
        pToolBar->addAction(QIcon(":/navig64/routing.png"), Tr("follow_route"), this, SLOT(OnFollowRoute()));
    act->setToolTip(Tr("follow_route_mouse_shortcut_tooltip"));
    pToolBar->addAction(QIcon(":/navig64/clear-route.png"), Tr("clear_route"), this, SLOT(OnClearRoute()));
    pToolBar->addAction(QIcon(":/navig64/settings-routing.png"), Tr("routing_settings"), this,
                        SLOT(OnRoutingSettings()));

    pToolBar->addSeparator();

    m_pCreateFeatureAction =
        pToolBar->addAction(QIcon(":/navig64/select.png"), Tr("create_feature"), this, SLOT(OnCreateFeatureClicked()));
    m_pCreateFeatureAction->setCheckable(true);
    m_pCreateFeatureAction->setToolTip(Tr("create_feature_tooltip"));
    m_pCreateFeatureAction->setShortcut(QKeySequence::New);

    pToolBar->addSeparator();

    m_selection = new PopupMenuHolder(this);

    // The order should be the same as in "enum class SelectionMode".
    m_selection->addAction(QIcon(":/navig64/selectmode.png"), Tr("roads_selection_mode"),
                           std::bind(&MainWindow::OnSwitchSelectionMode, this, SelectionMode::Features), true);
    m_selection->addAction(QIcon(":/navig64/city_boundaries.png"), Tr("city_boundaries_selection_mode"),
                           std::bind(&MainWindow::OnSwitchSelectionMode, this, SelectionMode::CityBoundaries), true);
    m_selection->addAction(QIcon(":/navig64/city_roads.png"), Tr("city_roads_selection_mode"),
                           std::bind(&MainWindow::OnSwitchSelectionMode, this, SelectionMode::CityRoads), true);
    m_selection->addAction(QIcon(":/navig64/test.png"), Tr("cross_mwm_segments_selection_mode"),
                           std::bind(&MainWindow::OnSwitchSelectionMode, this, SelectionMode::CrossMwmSegments), true);
    m_selection->addAction(QIcon(":/navig64/borders_selection.png"), Tr("mwms_borders_selection_mode"), this,
                           SLOT(OnSwitchMwmsBordersSelectionMode()), true);

    toolBtn = m_selection->create();
    toolBtn->setToolTip(Tr("selection_mode_mouse_tooltip"));
    pToolBar->addWidget(toolBtn);

    pToolBar->addAction(QIcon(":/navig64/clear.png"), Tr("clear"), this, SLOT(OnClearSelection()));

    pToolBar->addSeparator();

#endif  // NOT BUILD_DESIGNER

    // Add search button with "checked" behavior.
    m_pSearchAction =
        pToolBar->addAction(QIcon(":/navig64/search.png"), Tr("search"), this, SLOT(OnSearchButtonClicked()));
    m_pSearchAction->setCheckable(true);
    m_pSearchAction->setShortcut(QKeySequence::Find);

    m_rulerAction = pToolBar->addAction(QIcon(":/navig64/ruler.png"), Tr("ruler"), this, SLOT(OnRulerEnabled()));
    m_rulerAction->setToolTip(Tr("ruler_mouse_shortcuts_tooltip"));
    m_rulerAction->setCheckable(true);
    m_rulerAction->setChecked(false);

    pToolBar->addSeparator();

    m_pMyPositionAction =
        pToolBar->addAction(QIcon(":/navig64/location.png"), Tr("core_my_position"), this, SLOT(OnMyPosition()));

#ifdef BUILD_DESIGNER
    // Add "Build style" button
    if (!m_mapcssFilePath.isEmpty())
    {
      m_pBuildStyleAction =
          pToolBar->addAction(QIcon(":/navig64/run.png"), Tr("build_style"), this, SLOT(OnBuildStyle()));
      m_pBuildStyleAction->setCheckable(false);
      m_pBuildStyleAction->setToolTip(Tr("build_style"));

      m_pRecalculateGeomIndex = pToolBar->addAction(QIcon(":/navig64/geom.png"), Tr("recalculate_geometry_index"), this,
                                                    SLOT(OnRecalculateGeomIndex()));
      m_pRecalculateGeomIndex->setCheckable(false);
      m_pRecalculateGeomIndex->setToolTip(Tr("recalculate_geometry_index"));
    }

    // Add "Debug style" button
    m_pDrawDebugRectAction =
        pToolBar->addAction(QIcon(":/navig64/bug.png"), Tr("debug_style"), this, SLOT(OnDebugStyle()));
    m_pDrawDebugRectAction->setCheckable(true);
    m_pDrawDebugRectAction->setChecked(false);
    m_pDrawDebugRectAction->setToolTip(Tr("debug_style"));
    m_pDrawWidget->GetFramework().EnableDebugRectRendering(false);

    // Add "Get statistics" button
    m_pGetStatisticsAction =
        pToolBar->addAction(QIcon(":/navig64/chart.png"), Tr("get_statistics"), this, SLOT(OnGetStatistics()));
    m_pGetStatisticsAction->setCheckable(false);
    m_pGetStatisticsAction->setToolTip(Tr("get_statistics"));

    // Add "Run tests" button
    m_pRunTestsAction = pToolBar->addAction(QIcon(":/navig64/test.png"), Tr("run_tests"), this, SLOT(OnRunTests()));
    m_pRunTestsAction->setCheckable(false);
    m_pRunTestsAction->setToolTip(Tr("run_tests"));

    // Add "Build phone package" button
    m_pBuildPhonePackAction = pToolBar->addAction(QIcon(":/navig64/phonepack.png"), Tr("build_phone_package"), this,
                                                  SLOT(OnBuildPhonePackage()));
    m_pBuildPhonePackAction->setCheckable(false);
    m_pBuildPhonePackAction->setToolTip(Tr("build_phone_package"));
#endif  // BUILD_DESIGNER
  }

  pToolBar->addSeparator();
  qt::common::ScaleSlider::Embed(Qt::Vertical, *pToolBar, *m_pDrawWidget);

#ifndef NO_DOWNLOADER
  pToolBar->addSeparator();
  pToolBar->addAction(QIcon(":/navig64/download.png"), Tr("download_maps"), this, SLOT(ShowUpdateDialog()));
#endif  // NO_DOWNLOADER

  if (m_screenshotMode)
    pToolBar->setVisible(false);

  addToolBar(Qt::RightToolBarArea, pToolBar);
}

Framework & MainWindow::GetFramework() const
{
  return m_pDrawWidget->GetFramework();
}

void MainWindow::CreateCountryStatusControls()
{
  QHBoxLayout * mainLayout = new QHBoxLayout();
  m_downloadButton = CreateBlackControl<QPushButton>(Tr("download"));
  mainLayout->addWidget(m_downloadButton, 0, Qt::AlignHCenter);
  m_downloadButton->setVisible(false);
  connect(m_downloadButton, &QAbstractButton::released, this, &MainWindow::OnDownloadClicked);

  m_retryButton = CreateBlackControl<QPushButton>(Tr("downloader_retry"));
  mainLayout->addWidget(m_retryButton, 0, Qt::AlignHCenter);
  m_retryButton->setVisible(false);
  connect(m_retryButton, &QAbstractButton::released, this, &MainWindow::OnRetryDownloadClicked);

  m_downloadingStatusLabel = CreateBlackControl<QLabel>(Tr("downloading"));
  mainLayout->addWidget(m_downloadingStatusLabel, 0, Qt::AlignHCenter);
  m_downloadingStatusLabel->setVisible(false);

  m_pDrawWidget->setLayout(mainLayout);

  auto const OnCountryChanged = [this](storage::CountryId const & countryId)
  {
    m_downloadButton->setVisible(false);
    m_retryButton->setVisible(false);
    m_downloadingStatusLabel->setVisible(false);

    m_lastCountry = countryId;
    if (!storage::IsCountryIdValid(countryId))
      return;

    auto const & storage = GetFramework().GetStorage();
    storage::NodeAttrs attrs;
    storage.GetNodeAttrs(countryId, attrs);
    // Like on Android and iOS: only a missing map is shown, its terrain downloads silently.
    if (attrs.m_present)
      return;
    auto const status = attrs.m_status;
    auto const countryName = QString::fromStdString(storage.GetNodeLocalName(countryId));

    if (status == storage::NodeStatus::NotDownloaded)
    {
      m_downloadButton->setVisible(true);

      auto const size = m_dataSizeLocale.formattedDataSize(static_cast<qint64>(attrs.m_downloadSize), 0,
                                                           QLocale::DataSizeTraditionalFormat);
      m_downloadButton->setText(Tr("download_region_with_size").arg(countryName, size));
    }
    else if (status == storage::NodeStatus::Downloading || status == storage::NodeStatus::Applying)
    {
      m_downloadingStatusLabel->setText(Tr("downloader_process").arg(countryName));
      m_downloadingStatusLabel->setVisible(true);
    }
    else if (status == storage::NodeStatus::InQueue)
    {
      m_downloadingStatusLabel->setVisible(true);

      m_downloadingStatusLabel->setText(Tr("region_queued_for_download").arg(countryName));
    }
    else if (status != storage::NodeStatus::OnDisk && status != storage::NodeStatus::OnDiskOutOfDate)
    {
      m_retryButton->setVisible(true);

      m_retryButton->setText(Tr("retry_region_download").arg(countryName));
    }
  };

  GetFramework().SetCurrentCountryChangedListener(OnCountryChanged);

  GetFramework().GetStorage().Subscribe(
      [this, onChanged = std::move(OnCountryChanged)](storage::CountryId const & countryId)
  {
    if (countryId == m_lastCountry)
      onChanged(countryId);
  }, [this](storage::CountryId const & countryId, storage::Progress const & progress)
  {
    if (countryId != m_lastCountry || progress.m_mwmTotal == 0)
      return;
    QLocale const locale;
    auto const percent =
        locale.toString(static_cast<qulonglong>(progress.m_mwmDownloaded * 100 / progress.m_mwmTotal)) +
        locale.percent();
    m_downloadingStatusLabel->setText(
        Tr("downloading_region_progress")
            .arg(QString::fromStdString(GetFramework().GetStorage().GetNodeLocalName(countryId)), percent));
  });
}

void MainWindow::OnAbout()
{
  AboutDialog dlg(this);
  dlg.exec();
}

void MainWindow::OnLocationError(location::TLocationError errorCode)
{
  ASSERT_NOT_EQUAL(errorCode, location::ENoError, ());
  LOG(LWARNING, ("Location error:", errorCode));

  // Keep "My position" enabled so the user can retry after fixing the cause.
  if (m_pDrawWidget != nullptr)
    m_pDrawWidget->GetFramework().OnLocationError(errorCode);

  // The screenshot mode reports its progress in the status bar.
  if (!m_screenshotMode)
  {
    int constexpr kTimeoutMs = 5000;
    statusBar()->showMessage(errorCode == location::EGPSIsOff ? Tr("location_services_disabled_header")
                                                              : Tr("current_location_unknown_error_title"),
                             kTimeoutMs);
  }
}

void MainWindow::OnLocationUpdated(location::GpsInfo const & info)
{
  m_pDrawWidget->GetFramework().OnLocationUpdate(info);

  if (!m_screenshotMode)
    statusBar()->clearMessage();
}

void MainWindow::OnMyPosition()
{
  m_pDrawWidget->GetFramework().SwitchMyPositionNextMode();
}

void MainWindow::OnCreateFeatureClicked()
{
  if (m_pCreateFeatureAction->isChecked())
  {
    m_pDrawWidget->ChoosePositionModeEnable();
  }
  else
  {
    m_pDrawWidget->ChoosePositionModeDisable();
    m_pDrawWidget->CreateFeature();
  }
}

void MainWindow::OnSwitchSelectionMode(SelectionMode mode)
{
  if (m_selection->isChecked(mode))
  {
    m_selection->setCurrent(mode);
    m_pDrawWidget->SetSelectionMode(mode);
  }
  else
    OnClearSelection();
}

void MainWindow::OnSwitchMwmsBordersSelectionMode()
{
  MwmsBordersSelection dlg(this);
  auto const response = dlg.ShowModal();
  if (response == SelectionMode::Cancelled)
  {
    m_pDrawWidget->DropSelectionIfMWMBordersMode();
    return;
  }

  m_selection->setCurrent(SelectionMode::MWMBorders);
  m_pDrawWidget->SetSelectionMode(response);
}

void MainWindow::OnClearSelection()
{
  m_pDrawWidget->GetFramework().GetDrapeApi().Clear();
  m_pDrawWidget->SetSelectionMode({});

  m_selection->setMainIcon({});
}

void MainWindow::OnSearchButtonClicked()
{
  if (m_pSearchAction->isChecked())
    m_Docks[kSearchDock]->show();
  else
    m_Docks[kSearchDock]->hide();
}

void MainWindow::OnLoginMenuItem()
{
  OsmAuthDialog dlg(this);
  dlg.exec();
}

void MainWindow::OnUploadEditsMenuItem()
{
  std::string token;
  if (!settings::Get(kOauthTokenSetting, token) || token.empty())
  {
    OnLoginMenuItem();
  }
  else
  {
    auto & editor = osm::Editor::Instance();
    if (editor.HaveMapEditsOrNotesToUpload())
      editor.UploadChanges(token, {{"created_by", "Organic Maps " OMIM_OS_NAME}});
  }
}

void MainWindow::OnBeforeEngineCreation()
{
  m_pDrawWidget->GetFramework().SetMyPositionModeListener([this](location::EMyPositionMode mode, bool /*routingActive*/)
  { LocationStateModeChanged(mode); });
}

void MainWindow::OnPreferences()
{
  Framework & framework = m_pDrawWidget->GetFramework();
  PreferencesDialog dlg(this, framework);
  dlg.exec();

  framework.EnterForeground();
}

#ifdef BUILD_DESIGNER
void MainWindow::OnBuildStyle()
{
  try
  {
    build_style::BuildAndApply(m_mapcssFilePath);
    m_pDrawWidget->RefreshDrawingRules();

    bool enabled;
    if (!settings::Get(kEnabledAutoRegenGeomIndex, enabled))
      enabled = false;

    if (enabled)
    {
      build_style::NeedRecalculate = true;
      QMainWindow::close();
    }
  }
  catch (std::exception & e)
  {
    QMessageBox msgBox;
    msgBox.setWindowTitle("Error");
    msgBox.setText(e.what());
    msgBox.setStandardButtons(QMessageBox::Ok);
    msgBox.setDefaultButton(QMessageBox::Ok);
    msgBox.exec();
  }
}

void MainWindow::OnRecalculateGeomIndex()
{
  try
  {
    QMessageBox msgBox;
    msgBox.setWindowTitle("Warning");
    msgBox.setText("Geometry index will be regenerated. It can take a while.\nApplication may be closed and reopened!");
    msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    msgBox.setDefaultButton(QMessageBox::Yes);
    if (msgBox.exec() == QMessageBox::Yes)
    {
      build_style::NeedRecalculate = true;
      QMainWindow::close();
    }
  }
  catch (std::exception & e)
  {
    QMessageBox msgBox;
    msgBox.setWindowTitle("Error");
    msgBox.setText(e.what());
    msgBox.setStandardButtons(QMessageBox::Ok);
    msgBox.setDefaultButton(QMessageBox::Ok);
    msgBox.exec();
  }
}

void MainWindow::OnDebugStyle()
{
  bool const checked = m_pDrawDebugRectAction->isChecked();
  m_pDrawWidget->GetFramework().EnableDebugRectRendering(checked);
  m_pDrawWidget->RefreshDrawingRules();
}

void MainWindow::OnGetStatistics()
{
  try
  {
    QString text = build_style::GetCurrentStyleStatistics();
    InfoDialog dlg(QString("Style statistics"), text, NULL);
    dlg.exec();
  }
  catch (std::exception & e)
  {
    QMessageBox msgBox;
    msgBox.setWindowTitle("Error");
    msgBox.setText(e.what());
    msgBox.setStandardButtons(QMessageBox::Ok);
    msgBox.setDefaultButton(QMessageBox::Ok);
    msgBox.exec();
  }
}

void MainWindow::OnRunTests()
{
  try
  {
    std::pair<bool, QString> res = build_style::RunCurrentStyleTests();
    InfoDialog dlg(QString("Style tests: ") + (res.first ? "OK" : "FAILED"), res.second, NULL);
    dlg.exec();
  }
  catch (std::exception & e)
  {
    QMessageBox msgBox;
    msgBox.setWindowTitle("Error");
    msgBox.setText(e.what());
    msgBox.setStandardButtons(QMessageBox::Ok);
    msgBox.setDefaultButton(QMessageBox::Ok);
    msgBox.exec();
  }
}

void MainWindow::OnBuildPhonePackage()
{
  try
  {
    char const * const kStylesFolder = "styles";
    char const * const kClearStyleFolder = "clear";

    QString const targetDir = QFileDialog::getExistingDirectory(nullptr, "Choose output directory");
    if (targetDir.isEmpty())
      return;
    auto outDir = QDir(JoinPathQt({targetDir, kStylesFolder}));
    if (outDir.exists())
    {
      QMessageBox msgBox;
      msgBox.setWindowTitle("Warning");
      msgBox.setText(QString("Folder ") + outDir.absolutePath() + " will be deleted?");
      msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
      msgBox.setDefaultButton(QMessageBox::No);
      auto result = msgBox.exec();
      if (result == QMessageBox::No)
        throw std::runtime_error(std::string("Target directory exists: ") + outDir.absolutePath().toStdString());
    }

    QString const stylesDir = JoinPathQt({m_mapcssFilePath, "..", "..", ".."});
    if (!QDir(JoinPathQt({stylesDir, kClearStyleFolder})).exists())
      throw std::runtime_error(std::string("Styles folder is not found in ") + stylesDir.toStdString());

    QString text = build_style::RunBuildingPhonePack(stylesDir, targetDir);
    text.append("\nMobile device style package is in the directory: ");
    text.append(JoinPathQt({targetDir, kStylesFolder}));
    text.append(". Copy it to your mobile device.\n");
    InfoDialog dlg(QString("Building phone pack"), text, nullptr);
    dlg.exec();
  }
  catch (std::exception & e)
  {
    QMessageBox msgBox;
    msgBox.setWindowTitle("Error");
    msgBox.setText(e.what());
    msgBox.setStandardButtons(QMessageBox::Ok);
    msgBox.setDefaultButton(QMessageBox::Ok);
    msgBox.exec();
  }
}
#endif  // BUILD_DESIGNER

#ifndef NO_DOWNLOADER
void MainWindow::ShowUpdateDialog()
{
  UpdateDialog dlg(this, m_pDrawWidget->GetFramework(), m_dataSizeLocale);
  dlg.ShowModal();
  m_pDrawWidget->update();
}

#endif  // NO_DOWNLOADER

void MainWindow::CreateSearchBarAndPanel()
{
  CreatePanelImpl(kSearchDock, Qt::RightDockWidgetArea, Tr("search"), QKeySequence(), nullptr);

  m_Docks[kSearchDock]->setWidget(new SearchPanel(m_pDrawWidget, m_Docks[kSearchDock]));
}

void MainWindow::CreatePlacePagePanel()
{
  CreatePanelImpl(kPlacePageDock, Qt::LeftDockWidgetArea, Tr("placepage_title"), QKeySequence(), nullptr);

  // Deactivate map selection whenever the panel is hidden (X button on dock, action button, etc.).
  connect(m_Docks[kPlacePageDock], &QDockWidget::visibilityChanged, this, [this](bool visible)
  {
    if (!visible)
      GetFramework().DeactivateMapSelection();
  });
}

void MainWindow::ShowPlacePage(place_page::Info const & info)
{
  QDockWidget * dock = m_Docks[kPlacePageDock];

  bool developerMode = false;
  settings::TryGet(settings::kDeveloperMode, developerMode);

  QWidget * widget = developerMode ? static_cast<QWidget *>(new PlacePageDialogDeveloper(dock, m_pDrawWidget, info))
                                   : static_cast<QWidget *>(new PlacePageDialogUser(dock, m_pDrawWidget, info));

  QString title = Tr("placepage_title");
  if (info.IsBookmark())
    title = developerMode ? Tr("bookmark_title_with_type").arg(title) : Tr("placepage_bookmarked_title");
  else if (info.IsTrack())
    title = Tr("track_title_with_type").arg(title);
  dock->setWindowTitle(title);

  // setWidget takes ownership and deletes the previous widget.
  dock->setWidget(widget);
  dock->show();
  dock->raise();
}

void MainWindow::HidePlacePage()
{
  m_Docks[kPlacePageDock]->hide();
}

void MainWindow::CreatePanelImpl(size_t i, Qt::DockWidgetArea area, QString const & name, QKeySequence const & hotkey,
                                 char const * slot)
{
  ASSERT_LESS(i, m_Docks.size(), ());
  m_Docks[i] = new QDockWidget(name, this);

  addDockWidget(area, m_Docks[i]);

  // hide by default
  m_Docks[i]->hide();

  // register a hotkey to show panel
  if (slot && !hotkey.isEmpty())
  {
    QAction * pAct = new QAction(this);
    pAct->setShortcut(hotkey);
    connect(pAct, SIGNAL(triggered()), this, slot);
    addAction(pAct);
  }
}

void MainWindow::closeEvent(QCloseEvent * e)
{
  m_pDrawWidget->PrepareShutdown();
  e->accept();
}

void MainWindow::OnDownloadClicked()
{
  GetFramework().GetStorage().DownloadNode(m_lastCountry);
}

void MainWindow::OnRetryDownloadClicked()
{
  GetFramework().GetStorage().RetryDownloadNode(m_lastCountry);
}

void MainWindow::SetLayerEnabled(LayerType type, bool enable)
{
  auto & frm = m_pDrawWidget->GetFramework();
  switch (type)
  {
  // @todo Uncomment when we will integrate a traffic provider.
  // case TRAFFIC:
  //   frm.GetTrafficManager().SetEnabled(enable);
  //   frm.SaveTrafficEnabled(enable);
  //   break;
  case TRANSIT:
    frm.GetTransitManager().EnableTransitSchemeMode(enable);
    frm.SaveTransitSchemeEnabled(enable);
    break;
  case ISOLINES:
    frm.SetIsolinesEnabled(enable);
    frm.SaveIsolinesEnabled(enable);
    break;
  case OUTDOORS:
    frm.SaveOutdoorsEnabled(enable);
    if (enable)
      m_pDrawWidget->SetMapStyleToOutdoors();
    else
      m_pDrawWidget->SetMapStyleToDefault();
    break;
  case HIKING: frm.SetHikingEnabled(enable); break;
  case CYCLING: frm.SetCyclingEnabled(enable); break;
  }
}

void MainWindow::OnLayerEnabled(LayerType layer)
{
  SetLayerEnabled(layer, m_layers->isChecked(layer));
}

void MainWindow::OnRulerEnabled()
{
  m_pDrawWidget->SetRuler(m_rulerAction->isChecked());
}

void MainWindow::OnRoutePointSelected(RouteMarkType type)
{
  m_routing->setCurrent(type);
  m_pDrawWidget->SetRoutePointAddMode(type);
}

void MainWindow::OnFollowRoute()
{
  m_pDrawWidget->FollowRoute();
}

void MainWindow::OnClearRoute()
{
  m_pDrawWidget->ClearRoute();
}

void MainWindow::OnRoutingSettings()
{
  RoutingSettings dlg(this, m_pDrawWidget->GetFramework(), m_pDrawWidget->GetGuideTrackID());
  dlg.ShowModal();
}

void MainWindow::OnBookmarksAction()
{
  BookmarkDialog dlg(this, m_pDrawWidget->GetFramework());
  dlg.ShowModal();
  m_pDrawWidget->update();
}

}  // namespace qt
