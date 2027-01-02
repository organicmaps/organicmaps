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
  std::vector<osm::AllCuisines::value_type const *> m_displayedCuisines;
}

@property(nonatomic) UISearchController * searchViewController;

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
  [self filterCuisines:searchText.UTF8String];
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
  [self filterCuisines:""];
}

- (void)filterCuisines:(std::string const &)query
{
  m_displayedCuisines.clear();
  for (auto const & cuisine : m_allCuisines)
    if (query.empty() || search::ContainsNormalized(cuisine.second, query))
      m_displayedCuisines.push_back(&cuisine);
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

#pragma mark - UITableViewDataSource

- (UITableViewCell * _Nonnull)tableView:(UITableView * _Nonnull)tableView
                  cellForRowAtIndexPath:(NSIndexPath * _Nonnull)indexPath
{
  UITableViewCell * cell = [tableView dequeueDefaultCellForIndexPath:indexPath];
  auto const & [key, label] = *m_displayedCuisines[indexPath.row];
  cell.textLabel.text = @(label.c_str());
  BOOL const selected = std::ranges::find(m_selectedCuisines, key) != m_selectedCuisines.end();
  cell.accessoryType = selected ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
  cell.textLabel.numberOfLines = 0;
  return cell;
}

- (NSInteger)tableView:(UITableView * _Nonnull)tableView numberOfRowsInSection:(NSInteger)section
{
  return m_displayedCuisines.size();
}

#pragma mark - UITableViewDelegate

- (void)tableView:(UITableView * _Nonnull)tableView didSelectRowAtIndexPath:(NSIndexPath * _Nonnull)indexPath
{
  UITableViewCell * cell = [tableView cellForRowAtIndexPath:indexPath];
  [cell setSelected:NO animated:YES];
  auto const & key = m_displayedCuisines[indexPath.row]->first;
  auto const it = std::ranges::find(m_selectedCuisines, key);
  if (it == m_selectedCuisines.end())
  {
    m_selectedCuisines.push_back(key);
    cell.accessoryType = UITableViewCellAccessoryCheckmark;
  }
  else
  {
    m_selectedCuisines.erase(it);
    cell.accessoryType = UITableViewCellAccessoryNone;
  }
}

@end
