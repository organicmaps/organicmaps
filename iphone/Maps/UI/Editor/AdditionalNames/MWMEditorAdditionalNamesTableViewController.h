#import "MWMTableViewController.h"

#include <vector>

@protocol MWMEditorAdditionalNamesProtocol <NSObject>

- (void)addAdditionalName:(int8_t)languageIndex;

@end

@interface MWMEditorAdditionalNamesTableViewController : MWMTableViewController

- (void)configWithDelegate:(id<MWMEditorAdditionalNamesProtocol>)delegate
         excludedLanguages:(std::vector<int8_t> const &)excludedLanguages;

@end
