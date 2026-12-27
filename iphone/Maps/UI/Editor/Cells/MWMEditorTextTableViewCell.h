#import "MWMTableViewCell.h"

@protocol MWMEditorCellProtocol;

@interface MWMEditorTextFieldCell : MWMTableViewCell <UITextFieldDelegate>

- (void)configWithDelegate:(id<MWMEditorCellProtocol>)delegate
                      text:(NSString *)text
              errorMessage:(NSString *)errorMessage
                   isValid:(BOOL)isValid
              keyboardType:(UIKeyboardType)keyboardType;

@property(weak, nonatomic, readonly) IBOutlet UITextField * textField;

@end

@interface MWMEditorTextTableViewCell : MWMEditorTextFieldCell

- (void)configWithDelegate:(id<MWMEditorCellProtocol>)delegate
                      icon:(UIImage *)icon
                      text:(NSString *)text
               placeholder:(NSString *)placeholder
              keyboardType:(UIKeyboardType)keyboardType
            capitalization:(UITextAutocapitalizationType)capitalization;

- (void)configWithDelegate:(id<MWMEditorCellProtocol>)delegate
                      icon:(UIImage *)icon
                      text:(NSString *)text
               placeholder:(NSString *)placeholder
              errorMessage:(NSString *)errorMessage
                   isValid:(BOOL)isValid
              keyboardType:(UIKeyboardType)keyboardType
            capitalization:(UITextAutocapitalizationType)capitalization;

@end
