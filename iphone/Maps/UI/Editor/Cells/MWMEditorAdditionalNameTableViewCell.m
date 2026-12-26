#import "MWMEditorAdditionalNameTableViewCell.h"

@interface MWMEditorAdditionalNameTableViewCell ()

@property(weak, nonatomic) IBOutlet UIStackView * stackView;
@property(weak, nonatomic) IBOutlet UILabel * languageLabel;
@property(nonatomic, readwrite) NSInteger code;

@end

@implementation MWMEditorAdditionalNameTableViewCell

- (void)configWithDelegate:(id<MWMEditorCellProtocol>)delegate
                  langCode:(NSInteger)langCode
                  langName:(NSString *)langName
                      name:(NSString *)name
              errorMessage:(NSString *)errorMessage
                   isValid:(BOOL)isValid
              keyboardType:(UIKeyboardType)keyboardType
{
  self.code = langCode;
  self.languageLabel.text = langName;
  [super configWithDelegate:delegate text:name errorMessage:errorMessage isValid:isValid keyboardType:keyboardType];
}

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
  // Allow to tap on the whole cell to start editing.
  UIView * view = [super hitTest:point withEvent:event];
  if (view == self.stackView)
    return self.textField;
  return view;
}

@end
