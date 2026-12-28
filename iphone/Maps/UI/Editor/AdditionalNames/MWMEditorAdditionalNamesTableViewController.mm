#import "MWMEditorAdditionalNamesTableViewController.h"
#import "MWMTableViewCell.h"

#import <CoreApi/StringUtils+Core.h>

#include "coding/string_utf8_multilang.hpp"

#include <algorithm>

@interface MWMEditorAdditionalNamesTableViewController ()

@property(weak, nonatomic) id<MWMEditorAdditionalNamesProtocol> delegate;

@end

@implementation MWMEditorAdditionalNamesTableViewController
{
  std::vector<StringUtf8Multilang::Lang> m_languages;
}

- (void)configWithDelegate:(id<MWMEditorAdditionalNamesProtocol>)delegate
         excludedLanguages:(std::vector<int8_t> const &)excludedLanguages
{
  self.delegate = delegate;
  for (auto const & language : StringUtf8Multilang::GetSupportedLanguages())
    if (std::ranges::find(excludedLanguages, StringUtf8Multilang::GetLangIndex(language.m_code)) ==
        excludedLanguages.end())
      m_languages.push_back(language);

  std::ranges::sort(m_languages, {}, &StringUtf8Multilang::Lang::m_code);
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
