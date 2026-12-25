#import "MGKeyboard.h"

#import "MGCore.h"

@interface MGKeyboard () {
    BOOL _wanted;                      /* the app asked for it and has not asked it away */
    BOOL _closing;                     /* we are putting it away ourselves */
}
@property (nonatomic) BOOL up;
- (void)showKind:(int)kind flags:(int)flags enter:(int)enter;
- (void)hideAsked;
@end

static void k_show(void *user, int kind, int flags, int enter)
{
    MGKeyboard *k = (__bridge MGKeyboard *)user;
    dispatch_async(dispatch_get_main_queue(), ^{ [k showKind:kind flags:flags enter:enter]; });
}

static void k_hide(void *user)
{
    MGKeyboard *k = (__bridge MGKeyboard *)user;
    dispatch_async(dispatch_get_main_queue(), ^{ [k hideAsked]; });
}

@implementation MGKeyboard

/* UIKeyInput's text traits, which the keyboard reads from the first responder. */
@synthesize keyboardType, returnKeyType, autocapitalizationType, autocorrectionType, secureTextEntry;

- (instancetype)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.userInteractionEnabled = NO;
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(frameChanged:) name:UIKeyboardWillChangeFrameNotification object:nil];
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(willHide:) name:UIKeyboardWillHideNotification object:nil];
    }
    return self;
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }

- (megler_keyboard_host)host
{
    megler_keyboard_host h;
    memset(&h, 0, sizeof(h));
    h.user = (__bridge void *)self;
    h.show = k_show;
    h.hide = k_hide;
    return h;
}

- (BOOL)canBecomeFirstResponder { return YES; }

/* Android's kind of field, its flags and its Enter key, as iOS's keyboard traits. */
- (void)showKind:(int)kind flags:(int)flags enter:(int)enter
{
    static const UIReturnKeyType returns[] = { UIReturnKeyDone, UIReturnKeyDefault, UIReturnKeyGo, UIReturnKeySearch, UIReturnKeySend,
                                               UIReturnKeyNext, UIReturnKeyDefault };
    UIKeyboardType type = UIKeyboardTypeDefault;
    switch (kind) {
    case MEGLER_KEYBOARD_NUMBER: type = (flags & MEGLER_KEYBOARD_F_DECIMAL) ? UIKeyboardTypeDecimalPad : UIKeyboardTypeNumberPad; break;
    case MEGLER_KEYBOARD_NUMBER_PASSWORD: type = UIKeyboardTypeNumberPad; break;
    case MEGLER_KEYBOARD_PHONE: type = UIKeyboardTypePhonePad; break;
    case MEGLER_KEYBOARD_EMAIL: type = UIKeyboardTypeEmailAddress; break;
    case MEGLER_KEYBOARD_URL: type = UIKeyboardTypeURL; break;
    case MEGLER_KEYBOARD_DATETIME: type = UIKeyboardTypeNumbersAndPunctuation; break;
    default: break;
    }
    /* A number pad on a phone has no Return key: such a field's action could never be done. iPad's has one. */
    if ((type == UIKeyboardTypeNumberPad || type == UIKeyboardTypeDecimalPad || type == UIKeyboardTypePhonePad)
        && [UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPhone && !(flags & MEGLER_KEYBOARD_F_MULTILINE))
        type = UIKeyboardTypeNumbersAndPunctuation;
    self.keyboardType = type;
    self.secureTextEntry = kind == MEGLER_KEYBOARD_PASSWORD || kind == MEGLER_KEYBOARD_NUMBER_PASSWORD;
    self.returnKeyType = enter >= 0 && enter < (int)(sizeof(returns) / sizeof(returns[0])) ? returns[enter] : UIReturnKeyDefault;
    self.autocorrectionType = (flags & MEGLER_KEYBOARD_F_NO_SUGGESTIONS) || self.secureTextEntry ? UITextAutocorrectionTypeNo : UITextAutocorrectionTypeDefault;
    self.autocapitalizationType = (flags & MEGLER_KEYBOARD_F_CAP_ALL) ? UITextAutocapitalizationTypeAllCharacters
                                  : (flags & MEGLER_KEYBOARD_F_CAP_WORDS) ? UITextAutocapitalizationTypeWords
                                  : (flags & MEGLER_KEYBOARD_F_CAP_SENTENCES) ? UITextAutocapitalizationTypeSentences
                                                                              : UITextAutocapitalizationTypeNone;
    _wanted = YES;
    MGLog(@"keyboard: asked for, kind %d, flags 0x%x, Enter %d: iOS's type %d, Return %d", kind, flags, enter, (int)type, (int)self.returnKeyType);
    if (self.isFirstResponder) {
        /* Another field, or the same one again: the traits are taken anew. */
        [self reloadInputViews];
        return;
    }
    [self becomeFirstResponder];
}

- (void)hideAsked
{
    _wanted = NO;
    if (!self.isFirstResponder) return;
    MGLog(@"keyboard: asked away");
    _closing = YES;
    [self resignFirstResponder];
    _closing = NO;
}

- (void)close
{
    if (!self.isFirstResponder) return;
    _wanted = NO;
    _closing = YES;
    [self resignFirstResponder];
    _closing = NO;
    MGCALL0(megler_keyboard_closed);
}

- (void)frameChanged:(NSNotification *)n
{
    CGRect end = [n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
    UIView *root = self.superview;
    CGRect in;
    CGFloat covered;
    if (!root || !self.isFirstResponder) return;
    in = [root convertRect:[root.window convertRect:end fromWindow:nil] fromView:nil];
    covered = CGRectGetMaxY(root.bounds) - CGRectGetMinY(in);
    if (covered < 0 || CGRectGetMinY(in) >= CGRectGetMaxY(root.bounds)) covered = 0;
    if ((covered > 0) != self.up) MGLog(@"keyboard: %@ (%.0f points of the screen)", covered > 0 ? @"up" : @"down", covered);
    self.up = covered > 0;
    MGCALL1(megler_keyboard_height, (int)lround(covered * MGSurfaceScale()));
}

/* The keyboard goes: by the app's asking, or by the user's own key (the iPad's), which the app is to be told of. */
- (void)willHide:(NSNotification *)n
{
    if (!self.up && !_wanted) return;
    self.up = NO;
    MGCALL1(megler_keyboard_height, 0);
    if (!_closing && _wanted) {
        _wanted = NO;
        if (self.isFirstResponder) [self resignFirstResponder];
        MGCALL0(megler_keyboard_closed);
    }
}

- (BOOL)hasText { return YES; }

- (void)insertText:(NSString *)text
{
    if ([text isEqualToString:@"\n"]) {
        MGCALL1(megler_text_key, MEGLER_TEXT_ENTER);
        return;
    }
    MGCALL1(megler_text_commit, [text UTF8String]);
}

- (void)deleteBackward { MGCALL1(megler_text_key, MEGLER_TEXT_BACKSPACE); }

@end
