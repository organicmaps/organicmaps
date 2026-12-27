#import "MWMEditorTextTableViewCell.h"

@interface MWMEditorAdditionalNameTableViewCell : MWMEditorTextFieldCell

- (void)configWithDelegate:(id<MWMEditorCellProtocol>)delegate
                  langName:(NSString *)langName
                      name:(NSString *)name
              errorMessage:(NSString *)errorMessage
                   isValid:(BOOL)isValid
              keyboardType:(UIKeyboardType)keyboardType;

@end
