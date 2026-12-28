#include "qt/update_dialog.hpp"
#include "qt/qt_common/translations.hpp"

#include "storage/downloader_search_params.hpp"
#include "storage/storage_defines.hpp"

#include "platform/downloader_defines.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"

#include <functional>
#include <limits>

#include <QtCore/QLocale>
#include <QtCore/QPointer>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTreeWidget>
#include <QtWidgets/QVBoxLayout>

using namespace std;
using namespace storage;

enum
{
  KColumnIndexCountry,
  KColumnIndexStatus,  // The combined map and terrain status.
  KColumnIndexSize,    // The combined map and terrain size.
  KColumnIndexMatchedBy,
  KColumnIndexPositionInRanking,
  KNumberOfColumns
};

namespace
{
size_t const kInvalidPos = numeric_limits<int32_t>::max();
size_t const kIrrelevantPos = numeric_limits<int32_t>::max() - 1;

bool DeleteNotUploadedEditsConfirmation()
{
  QMessageBox msb;
  msb.setText(qt::Tr("downloader_unuploaded_edits_delete_map"));
  msb.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
  msb.setDefaultButton(QMessageBox::Cancel);
  return QMessageBox::Yes == msb.exec();
}
}  // namespace

namespace qt
{
UpdateDialog::UpdateDialog(QWidget * parent, Framework & framework, QLocale const & dataSizeLocale)
  : QDialog(parent, Qt::WindowTitleHint | Qt::WindowSystemMenuHint)
  , m_framework(framework)
  , m_dataSizeLocale(dataSizeLocale)
  , m_observerSlotId(0)
{
  setWindowModality(Qt::WindowModal);

  QPushButton * closeButton = new QPushButton(Tr("close"), this);
  closeButton->setDefault(true);
  connect(closeButton, &QAbstractButton::clicked, this, &UpdateDialog::OnCloseClick);

  m_tree = new QTreeWidget(this);
  m_tree->setColumnCount(KNumberOfColumns);
  QStringList columnLabels;
  columnLabels << Tr("downloader_country_column") << Tr("downloader_status_column") << Tr("downloader_size_column")
               << Tr("downloader_matched_by_column") << Tr("downloader_rank_column");
  m_tree->setHeaderLabels(columnLabels);

  m_tree->setColumnHidden(KColumnIndexPositionInRanking, true);

  m_tree->header()->setSectionResizeMode(KColumnIndexCountry, QHeaderView::ResizeToContents);
  m_tree->header()->setSectionResizeMode(KColumnIndexStatus, QHeaderView::ResizeToContents);
  m_tree->header()->setSectionResizeMode(KColumnIndexSize, QHeaderView::ResizeToContents);
  m_tree->header()->setSectionResizeMode(KColumnIndexMatchedBy, QHeaderView::ResizeToContents);
  m_tree->header()->setSectionResizeMode(KColumnIndexPositionInRanking, QHeaderView::ResizeToContents);

  connect(m_tree, &QTreeWidget::itemClicked, this, &UpdateDialog::OnItemClick);

  QHBoxLayout * horizontalLayout = new QHBoxLayout();
  horizontalLayout->addStretch();
  horizontalLayout->addWidget(closeButton);

  QLabel * localeLabel = new QLabel(Tr("locale_label"));
  QLineEdit * localeEdit = new QLineEdit(this);
  localeEdit->setText(m_locale.c_str());
  connect(localeEdit, &QLineEdit::textChanged, this, &UpdateDialog::OnLocaleTextChanged);

  QLabel * queryLabel = new QLabel(Tr("search_query_label"));
  QLineEdit * queryEdit = new QLineEdit(this);
  connect(queryEdit, &QLineEdit::textChanged, this, &UpdateDialog::OnQueryTextChanged);

  QGridLayout * inputLayout = new QGridLayout();
  // widget, row, column
  inputLayout->addWidget(localeLabel, 0, 0);
  inputLayout->addWidget(localeEdit, 0, 1);
  inputLayout->addWidget(queryLabel, 1, 0);
  inputLayout->addWidget(queryEdit, 1, 1);

  QVBoxLayout * verticalLayout = new QVBoxLayout();
  verticalLayout->addLayout(inputLayout);
  verticalLayout->addWidget(m_tree);
  verticalLayout->addLayout(horizontalLayout);
  setLayout(verticalLayout);

  setWindowTitle(Tr("download_maps"));
  resize(900, 600);

  // We want to receive all download progress and result events.
  using namespace std::placeholders;
  m_observerSlotId = GetStorage().Subscribe(bind(&UpdateDialog::OnCountryChanged, this, _1),
                                            bind(&UpdateDialog::OnCountryDownloadProgress, this, _1, _2));
}

UpdateDialog::~UpdateDialog()
{
  m_framework.GetSearchAPI().CancelSearch(search::Mode::Downloader);
  GetStorage().Unsubscribe(m_observerSlotId);
}

/// when user clicks on any map row in the table
void UpdateDialog::OnItemClick(QTreeWidgetItem * item, int column)
{
  CountryId const countryId = GetCountryIdByTreeItem(item);

  Storage & st = GetStorage();

  NodeAttrs attrs;
  st.GetNodeAttrs(countryId, attrs);

  CountriesVec children;
  st.GetChildren(countryId, children);

  // For group process only click on the column #.
  if (!children.empty() && column != KColumnIndexStatus)
    return;

  switch (attrs.m_status)
  {
  case NodeStatus::OnDiskOutOfDate:
  {
    // Map is already downloaded, so ask user about deleting.
    QMessageBox ask(this);
    ask.setIcon(QMessageBox::Question);
    ask.setText(Tr("update_or_delete_region_confirmation").arg(countryId.c_str()));
    QPushButton * const btnUpdate = ask.addButton(Tr("refresh"), QMessageBox::ActionRole);
    QPushButton * const btnDelete = ask.addButton(Tr("delete"), QMessageBox::ActionRole);
    QPushButton * const btnCancel = ask.addButton(Tr("cancel"), QMessageBox::NoRole);
    UNUSED_VALUE(btnCancel);

    ask.exec();

    QAbstractButton * const res = ask.clickedButton();

    if (res == btnUpdate)
      st.UpdateNode(countryId);
    else if (res == btnDelete)
    {
      if (!m_framework.HasUnsavedEdits(countryId) || DeleteNotUploadedEditsConfirmation())
        st.DeleteNode(countryId);
    }
  }
  break;

  case NodeStatus::OnDisk:
  {
    // Map is already downloaded, so ask user about deleting.
    QMessageBox ask(this);
    ask.setIcon(QMessageBox::Question);
    ask.setText(Tr("delete_region_confirmation").arg(countryId.c_str()));
    QPushButton * const btnDelete = ask.addButton(Tr("delete"), QMessageBox::ActionRole);
    QPushButton * const btnCancel = ask.addButton(Tr("cancel"), QMessageBox::NoRole);
    UNUSED_VALUE(btnCancel);

    ask.exec();

    QAbstractButton * const res = ask.clickedButton();

    if (res == btnDelete)
    {
      if (!m_framework.HasUnsavedEdits(countryId) || DeleteNotUploadedEditsConfirmation())
        st.DeleteNode(countryId);
    }
  }
  break;

  case NodeStatus::NotDownloaded:
  case NodeStatus::Error:
  case NodeStatus::Partly: st.DownloadNode(countryId); break;

  case NodeStatus::InQueue:
  case NodeStatus::Downloading: st.CancelDownloadNode(countryId); break;

  case NodeStatus::Applying:
    // Do nothing.
    break;

  default: ASSERT(false, ("We shouldn't be here")); break;
  }
}

void UpdateDialog::OnCloseClick()
{
  done(0);
}

void UpdateDialog::OnLocaleTextChanged(QString const & text)
{
  m_locale.assign(text.toStdString());
  strings::Trim(m_locale);

  RefillTree();
}

void UpdateDialog::OnQueryTextChanged(QString const & text)
{
  m_query.assign(text.toStdString());

  RefillTree();
}

void UpdateDialog::RefillTree()
{
  ++m_fillTreeTimestamp;

  string trimmed = m_query;
  strings::Trim(trimmed);

  if (trimmed.empty())
    FillTree();
  else
    StartSearchInDownloader();
}

void UpdateDialog::StartSearchInDownloader()
{
  CHECK(!m_query.empty(), ());

  auto const timestamp = m_fillTreeTimestamp;

  DownloaderSearchParams params{
      m_query, m_locale,
      // m_onResults
      [self = QPointer<UpdateDialog>(this), timestamp](DownloaderSearchResults const & results)
  {
    // Cancellation does not remove results already queued for the GUI thread.
    if (!self || timestamp != self->m_fillTreeTimestamp)
      return;

    Filter filter;
    for (size_t i = 0; i < results.m_results.size(); ++i)
    {
      auto const & res = results.m_results[i];
      auto const added = filter.emplace(res.m_countryId, make_pair(i + 1, res.m_matchedName));
      if (!added.second)
        LOG(LWARNING, ("Duplicate CountryId in results for query:", results.m_query));
    }

    self->FillTree(&filter);
  }};

  m_framework.GetSearchAPI().SearchInDownloader(std::move(params));
}

void UpdateDialog::FillTree(Filter const * filter)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_tree->setSortingEnabled(false);
  m_tree->clear();
  m_treeItemByCountryId.clear();

  auto const rootId = m_framework.GetStorage().GetRootId();
  FillTreeImpl(nullptr /* parent */, rootId, filter);

  // Expand the root.
  ASSERT_EQUAL(m_tree->topLevelItemCount(), 1, ());
  m_tree->topLevelItem(0)->setExpanded(true);

  // Sort alphabetically when no filter is active; by ranking otherwise.
  m_tree->sortItems(filter ? KColumnIndexPositionInRanking : KColumnIndexCountry, Qt::AscendingOrder);
  m_tree->setSortingEnabled(true);
}

void UpdateDialog::FillTreeImpl(QTreeWidgetItem * parent, CountryId const & countryId, Filter const * filter)
{
  CountriesVec children;
  GetStorage().GetChildren(countryId, children);

  size_t rank = kIrrelevantPos;
  QString matchedBy;
  if (filter)
  {
    auto const it = filter->find(countryId);
    if (it != filter->end())
    {
      rank = it->second.first;
      matchedBy = QString::fromStdString(it->second.second);
      filter = nullptr;  // A matching group includes its entire subtree.
    }
    else
    {
      if (parent && children.empty())
        return;
      rank = kInvalidPos;
    }
  }

  auto * item = new QTreeWidgetItem(parent);
  for (auto const & child : children)
    FillTreeImpl(item, child, filter);

  if (filter && parent && item->childCount() == 0)
  {
    delete item;
    return;
  }

  item->setText(KColumnIndexCountry, QString::fromStdString(GetStorage().GetNodeLocalName(countryId)));
  item->setData(KColumnIndexCountry, Qt::UserRole, QString::fromStdString(countryId));
  item->setData(KColumnIndexPositionInRanking, Qt::DisplayRole, static_cast<qint64>(rank));
  item->setText(KColumnIndexMatchedBy, matchedBy);
  if (!parent)
    m_tree->addTopLevelItem(item);

  m_treeItemByCountryId.emplace(countryId, item);
  UpdateRowWithCountryInfo(item, countryId);
}

void UpdateDialog::UpdateRowWithCountryInfo(CountryId const & countryId)
{
  auto const [first, last] = m_treeItemByCountryId.equal_range(countryId);
  for (auto it = first; it != last; ++it)
    UpdateRowWithCountryInfo(it->second, countryId);
}

void UpdateDialog::UpdateRowWithCountryInfo(QTreeWidgetItem * item, CountryId const & countryId)
{
  NodeAttrs attrs;
  GetStorage().GetNodeAttrs(countryId, attrs);
  QString status;
  switch (attrs.m_status)
  {
  case NodeStatus::NotDownloaded:
  case NodeStatus::Partly:
    ASSERT_GREATER(attrs.m_mwmSize, 0, (countryId));
    status = Tr("click_to_download");
    break;
  case NodeStatus::OnDisk: status = Tr("installed_click_to_delete"); break;
  case NodeStatus::OnDiskOutOfDate: status = Tr("out_of_date_click_to_update_or_delete"); break;
  case NodeStatus::Error: status = Tr("country_status_download_failed"); break;
  case NodeStatus::Downloading: status = Tr("downloading"); break;
  case NodeStatus::Applying:
    status = Tr("downloader_applying").arg(QString::fromStdString(attrs.m_nodeLocalName));
    break;
  case NodeStatus::InQueue: status = Tr("downloader_queued"); break;
  case NodeStatus::Undefined: UNREACHABLE();
  }
  item->setText(KColumnIndexStatus, status);

  if (attrs.m_mwmSize > 0)
  {
    auto const formatSize = [this](auto bytes)
    { return m_dataSizeLocale.formattedDataSize(bytes, 0, QLocale::DataSizeTraditionalFormat); };
    item->setText(KColumnIndexSize,
                  Tr("downloader_of")
                      .arg(formatSize(attrs.m_downloadingProgress.m_bytesDownloaded), formatSize(attrs.m_mwmSize)));
  }
}

CountryId UpdateDialog::GetCountryIdByTreeItem(QTreeWidgetItem * item)
{
  return item->data(KColumnIndexCountry, Qt::UserRole).toString().toStdString();
}

void UpdateDialog::OnCountryChanged(CountryId const & countryId)
{
  UpdateRowWithCountryInfo(countryId);

  // Core reports ancestors except the root.
  auto const & root = GetStorage().GetRootId();
  if (countryId != root)
    UpdateRowWithCountryInfo(root);
}

void UpdateDialog::OnCountryDownloadProgress(CountryId const & countryId, storage::Progress const & snapshot)
{
  auto const progress = snapshot.GetCombined();
  if (progress.m_bytesTotal == 0)
    return;
  auto const [first, last] = m_treeItemByCountryId.equal_range(countryId);
  if (first == last)
    return;
  QLocale const locale;
  auto const percent =
      locale.toString(static_cast<qulonglong>(progress.m_bytesDownloaded * 100 / progress.m_bytesTotal)) +
      locale.percent();
  for (auto it = first; it != last; ++it)
    it->second->setText(KColumnIndexSize, percent);
}

void UpdateDialog::ShowModal()
{
  // If called for the first time.
  if (!m_tree->topLevelItemCount())
    FillTree();

  exec();
}

void UpdateDialog::FillTreeForTesting()
{
  FillTree();
}

}  // namespace qt
