#import <UIKit/UIKit.h>
#include "Core/Platform.hpp"
#include "Core/Platform/Accessibility.hpp"
#include <algorithm>

using namespace Funke::Platform;

static NSString* UIString(const std::string& value) {
	return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding] ?: @"";
}

@interface FunkeElement : UIAccessibilityElement
@property(nonatomic) uint64_t session;
@property(nonatomic) uint64_t key;
@property(nonatomic) uint32_t actions;
@property(nonatomic) uint32_t role;
@end

@implementation FunkeElement
- (BOOL)accessibilityActivate {
	if (self.role == 7) return RequestAccessibility(self.session, self.key, 1);
	for (uint32_t action : { 2u, 64u, 32u, 1u })
		if (self.actions & action) return RequestAccessibility(self.session, self.key, action);
	return NO;
}
- (void)accessibilityIncrement { RequestAccessibility(self.session, self.key, 4); }
- (void)accessibilityDecrement { RequestAccessibility(self.session, self.key, 8); }
- (BOOL)accessibilityPerformEscape { return RequestAccessibility(self.session, self.key, 128); }
- (void)accessibilityElementDidBecomeFocused {
	if (self.actions & 16) RequestAccessibility(self.session, self.key, 16);
}
@end

// SDL runs the iOS player on the main thread. Keep element identity across layout and value changes.
void Funke::Platform::UpdateVoiceOver(void* window, uint64_t session, const std::vector<AccessibleItem>& items) {
	static __weak UIView* previous;
	static NSArray* saved;
	static NSMutableDictionary<NSNumber*, FunkeElement*>* elements;
	static uint64_t active;
	UIWindow* ui = (__bridge UIWindow*)window;
	UIView* view = ui.rootViewController.view;
	if (active != session || previous != view) {
		if (previous) previous.accessibilityElements = saved;
		saved = view.accessibilityElements;
		previous = view;
		active = session;
		elements = [NSMutableDictionary dictionary];
	}
	if (!view) return;
	NSMutableArray* order = [NSMutableArray array];
	NSMutableDictionary* current = [NSMutableDictionary dictionary];
	FunkeElement* focus = nil;
	const CGFloat scale = view.contentScaleFactor ?: 1;
	for (const auto& item : items) {
		NSNumber* key = @(item.Id);
		FunkeElement* element = elements[key] ?: [[FunkeElement alloc] initWithAccessibilityContainer:view];
		element.session = session;
		element.key = item.Id;
		element.role = item.Role;
		element.actions = item.Actions;
		element.accessibilityLabel = UIString(item.Name);
		element.accessibilityValue = item.Role == 4 ? ((item.State & 8) ? @"On" : @"Off") : UIString(item.Text);
		element.accessibilityFrameInContainerSpace = CGRectMake(item.X / scale, item.Y / scale, item.Width / scale, item.Height / scale);
		UIBezierPath* path = nil;
		if (item.Shape.Count) {
			path = [UIBezierPath bezierPath];
			for (uint32_t i = 0; i < item.Shape.Count; ++i) {
				const auto& point = item.Shape.Points[i];
				const CGPoint p = CGPointMake(point.X / scale, point.Y / scale);
				if (i == 0) [path moveToPoint:p];
				else [path addLineToPoint:p];
			}
			[path closePath];
		}
		element.accessibilityPath = path ? UIAccessibilityConvertPathToScreenCoordinates(path, view) : nil;
		UIAccessibilityTraits traits = UIAccessibilityTraitNone;
		if (item.State & 1) traits |= UIAccessibilityTraitNotEnabled;
		if (item.State & 8) traits |= UIAccessibilityTraitSelected;
		if (item.Role == 1) traits |= UIAccessibilityTraitStaticText;
		if (item.Role == 11) traits |= UIAccessibilityTraitLink;
		if (item.Role == 2) traits |= UIAccessibilityTraitImage;
		if (item.Role == 3 || item.Role == 4 || item.Role == 10) traits |= UIAccessibilityTraitButton;
		if (item.Actions & 12) traits |= UIAccessibilityTraitAdjustable;
		element.accessibilityTraits = traits;
		if (item.Role == 7) element.accessibilityHint = (item.State & 4) ? @"Read only" : @"Double tap to edit";
		if (item.State & 2) focus = element;
		[order addObject:element];
		current[key] = element;
	}
	const bool changed = ![view.accessibilityElements isEqualToArray:order];
	elements = current;
	view.accessibilityElements = order;
	if (changed) UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, focus);
}

@interface FunkeKeyboard : UITextView <UITextViewDelegate>
@property(nonatomic) int64_t revision;
@property(nonatomic) BOOL multiline;
@property(nonatomic) BOOL synchronizing;
@end

@implementation FunkeKeyboard
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent*)event { return NO; }
- (void)publish:(BOOL)submit dismiss:(BOOL)dismiss {
	if (self.synchronizing || !self.revision) return;
	NSString* text = self.text ?: @"";
	auto offset = [&](UITextPosition* pos) -> int {
		NSInteger index = [self offsetFromPosition:self.beginningOfDocument toPosition:pos];
		index = std::clamp<NSInteger>(index, 0, text.length);
		return int([[text substringToIndex:index] lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
	};
	UITextRange* selection = self.selectedTextRange;
	UITextRange* mark = self.markedTextRange;
	bool marked = mark && !mark.empty && !submit && !dismiss;
	int end = int([text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
	PushKeyboardField(self.revision, { std::string(text.UTF8String, end),
		selection ? offset(selection.start) : end, selection ? offset(selection.end) : end,
		marked ? offset(mark.start) : -1, marked ? offset(mark.end) : -1, bool(submit), bool(dismiss) });
}
- (void)textViewDidChange:(UITextView*)view { [self publish:NO dismiss:NO]; }
- (void)textViewDidChangeSelection:(UITextView*)view { [self publish:NO dismiss:NO]; }
- (void)textViewDidEndEditing:(UITextView*)view { [self publish:NO dismiss:YES]; }
- (void)setMarkedText:(NSString*)text selectedRange:(NSRange)selection {
	[super setMarkedText:text selectedRange:selection];
	[self publish:NO dismiss:NO];
}
- (void)unmarkText {
	[super unmarkText];
	[self publish:NO dismiss:NO];
}
- (BOOL)textView:(UITextView*)view shouldChangeTextInRange:(NSRange)range replacementText:(NSString*)replacement {
	if (self.multiline || ![replacement isEqualToString:@"\n"]) return YES;
	[self publish:YES dismiss:YES];
	[self resignFirstResponder];
	return NO;
}
@end

static FunkeKeyboard* keyboard;

void Funke::Platform::SetUIKitKeyboard(int64_t revision, const KeyboardSelection& field, bool multiline) {
	if (!revision) {
		keyboard.revision = 0;
		[keyboard resignFirstResponder];
		[keyboard removeFromSuperview];
		keyboard = nil;
		return;
	}
	if (!keyboard) {
		UIWindow* window = nil;
		for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
			if (![scene isKindOfClass:UIWindowScene.class]) continue;
			window = ((UIWindowScene*)scene).keyWindow;
			if (window) break;
		}
		if (!window) return;
		keyboard = [[FunkeKeyboard alloc] initWithFrame:CGRectMake(0, 0, 1, 1)];
		keyboard.delegate = keyboard;
		keyboard.alpha = 0.01;
		keyboard.accessibilityElementsHidden = YES;
		keyboard.isAccessibilityElement = NO;
		[window.rootViewController.view addSubview:keyboard];
	}
	keyboard.synchronizing = YES;
	keyboard.revision = revision;
	keyboard.multiline = multiline;
	keyboard.returnKeyType = multiline ? UIReturnKeyDefault : UIReturnKeyDone;
	keyboard.text = UIString(field.Text);
	auto index = [&](int bytes) {
		return UIString(field.Text.substr(0, std::min(field.Text.size(), size_t(bytes)))).length;
	};
	const NSUInteger start = index(std::min(field.Anchor, field.Caret));
	const NSUInteger end = index(std::max(field.Anchor, field.Caret));
	if (field.MarkStart >= 0 && field.MarkEnd > field.MarkStart) {
		NSUInteger a = index(field.MarkStart), b = index(field.MarkEnd);
		NSRange mark = NSMakeRange(a, b - a);
		keyboard.selectedRange = mark;
		auto p = std::clamp(start, a, b);
		[keyboard setMarkedText:[keyboard.text substringWithRange:mark] selectedRange:NSMakeRange(p-a, std::clamp(end, p, b)-p)];
	} else keyboard.selectedRange = NSMakeRange(start, end-start);
	if (!keyboard.isFirstResponder) [keyboard becomeFirstResponder];
	else [keyboard reloadInputViews];
	keyboard.synchronizing = NO;
}

void Funke::Platform::MoveKeyboardArea(int x, int y, int width, int height) {
	if (!keyboard) return;
	const CGFloat scale = keyboard.superview.contentScaleFactor ?: 1;
	const CGRect frame = CGRectMake(x/scale, y/scale, std::max(1,width)/scale, std::max(1,height)/scale);
	if (!CGRectEqualToRect(keyboard.frame, frame)) keyboard.frame = frame;
}
