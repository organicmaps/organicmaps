#include "indexer/yes_no_unknown.hpp"

@protocol MWMEditorCellProtocol <NSObject>

- (void)cell:(UITableViewCell *)cell changedText:(NSString *)changeText;
- (void)cell:(UITableViewCell *)cell changeSwitch:(BOOL)changeSwitch;
- (void)cell:(UITableViewCell *)cell changeSegmented:(YesNoUnknown)changeSegmented;
- (void)cellDidPressButton:(UITableViewCell *)cell;
- (void)editorCellDidHideError;

@end
