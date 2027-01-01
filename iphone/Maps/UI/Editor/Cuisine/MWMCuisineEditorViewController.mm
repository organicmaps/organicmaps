#import "MWMCuisineEditorViewController.h"
#import "MWMKeyboard.h"
#import "MWMTableViewCell.h"
#import "SwiftBridge.h"

#include "indexer/cuisines.hpp"
#include "indexer/search_string_utils.hpp"

#include <algorithm>

@interface MWMCuisineEditorViewController () <UISearchBarDelegate, MWMKeyboardObserver>
{
  osm::AllCuisines m_allCuisines;
  std::vector<std::string> m_selectedCuisines;
  osm::AllCuisines m_filteredCuisines;
  osm::AllCuisines m_untranslatedCuisines;
}

@property(nonatomic) UISearchController * searchViewController;
@property(nonatomic) BOOL isSearch;

@end

@implementation MWMCuisineEditorViewController

- (void)viewDidLoad
{
  [super viewDidLoad];
  [self configNavBar];
  [self configSearchBar];
  [self configData];
  [MWMKeyboard addObserver:self];
}

- (UIStatusBarStyle)preferredStatusBarStyle
{
  return UIStatusBarStyleLightContent;
}

#pragma mark - MWMKeyboard

- (void)onKeyboardAnimation
{
  UIEdgeInsets const contentInsets = {.bottom = [MWMKeyboard keyboardHeight]};
  self.tableView.contentInset = contentInsets;
  self.tableView.scrollIndicatorInsets = contentInsets;
}

#pragma mark - UISearchBarDelegate

- (void)searchBar:(UISearchBar *)searchBar textDidChange:(NSString *)searchText
{
  self.isSearch = searchText.length != 0;
  m_filteredCuisines.clear();
  if (self.isSearch)
  {
    std::string const query = searchText.UTF8String;
    for (auto const & cuisine : m_allCuisines)
      if (search::ContainsNormalized(cuisine.second, query))
        m_filteredCuisines.push_back(cuisine);
  }
  [self.tableView reloadData];
}

- (void)searchBarCancelButtonClicked:(UISearchBar *)searchBar
{
  [searchBar resignFirstResponder];
  searchBar.text = @"";
  [self searchBar:searchBar textDidChange:@""];
}

- (void)searchBarSearchButtonClicked:(UISearchBar *)searchBar
{
  [searchBar resignFirstResponder];
}

- (UIBarPosition)positionForBar:(id<UIBarPositioning>)bar
{
  return UIBarPositionTopAttached;
}

#pragma mark - Configuration

- (void)configNavBar
{
  self.title = L(@"cuisine");
  self.navigationItem.leftBarButtonItem =
      [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemCancel
                                                    target:self
                                                    action:@selector(onCancel)];
  self.navigationItem.rightBarButtonItem =
      [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone
                                                    target:self
                                                    action:@selector(onDone)];
  self.navigationController.navigationBar.barStyle = UIBarStyleBlack;
}

- (void)configSearchBar
{
  self.searchViewController = [[UISearchController alloc] initWithSearchResultsController:nil];
  self.searchViewController.obscuresBackgroundDuringPresentation = NO;
  self.searchViewController.hidesNavigationBarDuringPresentation = NO;
  self.searchViewController.searchBar.placeholder = L(@"search");
  self.searchViewController.searchBar.delegate = self;
  [self.searchViewController.searchBar applyTheme];
  self.navigationItem.searchController = self.searchViewController;
  if (@available(iOS 26.0, *))
    // The search bar will appear at the bottom of the iPhone screen and cannot be hidden.
    self.navigationItem.hidesSearchBarWhenScrolling = YES;
  else
    self.navigationItem.hidesSearchBarWhenScrolling = NO;
}

- (void)configData
{
  m_allCuisines = osm::GetCuisines();
  m_selectedCuisines = [self.delegate selectedCuisines];
  for (auto const & key : m_selectedCuisines)
    if (std::ranges::find(m_allCuisines, key, &osm::AllCuisines::value_type::first) == m_allCuisines.end())
      m_untranslatedCuisines.emplace_back(key, key);
}

#pragma mark - Actions

- (void)onCancel
{
  [self.navigationController popViewControllerAnimated:YES];
}

- (void)onDone
{
  [self.delegate setSelectedCuisines:m_selectedCuisines];
  [self onCancel];
}

#pragma mark - MWMCuisineEditorTableViewCellProtocol

- (void)change:(std::string const &)key selected:(BOOL)selected
{
  if (selected)
    m_selectedCuisines.push_back(key);
  else
    m_selectedCuisines.erase(std::find(m_selectedCuisines.begin(), m_selectedCuisines.end(), key));
}

#pragma mark - UITableViewDataSource

- (UITableViewCell * _Nonnull)tableView:(UITableView * _Nonnull)tableView
                  cellForRowAtIndexPath:(NSIndexPath * _Nonnull)indexPath
{
  UITableViewCell * cell = [tableView dequeueDefaultCellForIndexPath:indexPath];
  auto const & [key, label] = [self dataSourceForSection:indexPath.section][indexPath.row];
  cell.textLabel.text = @(label.c_str());
  BOOL const selected =
      std::find(m_selectedCuisines.begin(), m_selectedCuisines.end(), key) != m_selectedCuisines.end();
  cell.accessoryType = selected ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
  cell.textLabel.numberOfLines = 0;
  return cell;
}

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tableView
{
  return self.isSearch || m_untranslatedCuisines.empty() ? 1 : 2;
}

- (NSInteger)tableView:(UITableView * _Nonnull)tableView numberOfRowsInSection:(NSInteger)section
{
  return [self dataSourceForSection:section].size();
}

- (osm::AllCuisines const &)dataSourceForSection:(NSInteger)section
{
  if (self.isSearch)
    return m_filteredCuisines;
  return section == 0 && !m_untranslatedCuisines.empty() ? m_untranslatedCuisines : m_allCuisines;
}

#pragma mark - UITableViewDelegate

- (void)tableView:(UITableView * _Nonnull)tableView didSelectRowAtIndexPath:(NSIndexPath * _Nonnull)indexPath
{
  UITableViewCell * cell = [tableView cellForRowAtIndexPath:indexPath];
  [cell setSelected:NO animated:YES];
  BOOL const isAlreadySelected = cell.accessoryType == UITableViewCellAccessoryCheckmark;
  cell.accessoryType = isAlreadySelected ? UITableViewCellAccessoryNone : UITableViewCellAccessoryCheckmark;
  [self change:[self dataSourceForSection:indexPath.section][indexPath.row].first selected:!isAlreadySelected];
}

@end
