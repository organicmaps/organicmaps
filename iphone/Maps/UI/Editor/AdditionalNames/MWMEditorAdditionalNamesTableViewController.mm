#import "MWMEditorAdditionalNamesTableViewController.h"
#import "MWMTableViewCell.h"

#import <CoreApi/StringUtils+Core.h>

#include "platform/preferred_languages.hpp"

#include "base/stl_helpers.hpp"

@interface MWMEditorAdditionalNamesTableViewController ()

@property(weak, nonatomic) id<MWMEditorAdditionalNamesProtocol> delegate;

@end

@implementation MWMEditorAdditionalNamesTableViewController
{
  StringUtf8Multilang::Languages m_languages;
}

- (void)configWithDelegate:(id<MWMEditorAdditionalNamesProtocol>)delegate
                           name:(osm::FeatureNames const &)name
    additionalSkipLanguageCodes:(std::vector<NSInteger> const &)additionalSkipLanguageCodes
{
  self.delegate = delegate;
  m_languages = languages::GetSortedLanguages(true /* includeServiceLangs */, languages::GetCurrentUiLocale());
  m_languages.erase_if([&](auto const & language)
  {
    auto const index = StringUtf8Multilang::GetLangIndex(language.m_code);
    // The editor always has a local-name field, even when it is empty.
    return index == StringUtf8Multilang::kDefaultCode || name.Has(index) ||
           base::IsExist(additionalSkipLanguageCodes, index);
  });
}

- (void)viewDidLoad
{
  [super viewDidLoad];
  self.title = L(@"choose_language");
}

#pragma mark - UITableViewDataSource

- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)indexPath
{
  MWMTableViewSubtitleCell * cell = [tableView dequeueReusableCellWithIdentifier:MWMTableViewSubtitleCell.className
                                                                    forIndexPath:indexPath];
  NSInteger const index = indexPath.row;
  StringUtf8Multilang::Lang const & lang = m_languages[index];
  cell.textLabel.text = ToNSString(lang.m_name);
  cell.detailTextLabel.text = ToNSString(lang.m_code);
  cell.accessoryType = UITableViewCellAccessoryNone;
  return cell;
}

- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section
{
  return m_languages.size();
}

#pragma mark - UITableViewDelegate

- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)indexPath
{
  NSInteger const index = indexPath.row;
  StringUtf8Multilang::Lang const & language = m_languages[index];

  [self.delegate addAdditionalName:StringUtf8Multilang::GetLangIndex(language.m_code)];
  [self.navigationController popViewControllerAnimated:YES];
}

@end
