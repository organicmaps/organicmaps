#import "MWMEditorTextTableViewCell.h"

@interface MWMEditorAdditionalNameTableViewCell : MWMEditorTextFieldCell

@property(nonatomic, readonly) NSInteger code;

- (void)configWithDelegate:(id<MWMEditorCellProtocol>)delegate
                  langCode:(NSInteger)langCode
                  langName:(NSString *)langName
                      name:(NSString *)name
              errorMessage:(NSString *)errorMessage
                   isValid:(BOOL)isValid
              keyboardType:(UIKeyboardType)keyboardType;

@end
