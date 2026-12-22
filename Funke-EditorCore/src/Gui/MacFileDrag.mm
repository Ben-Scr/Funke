#include "Gui/MacFileDrag.hpp"

#import <Cocoa/Cocoa.h>

// The dragging session keeps its source alive only weakly, so one process-wide instance serves every drag.
@interface FunkeFileDragSource : NSObject <NSDraggingSource>
@property(nonatomic) NSInteger windowNumber;
@end

@implementation FunkeFileDragSource

- (NSDragOperation)draggingSession:(NSDraggingSession*)session
	sourceOperationMaskForDraggingContext:(NSDraggingContext)context
{
	(void)session;
	// SDL registers the editor windows for file drops: a drop back into the editor would import
	// the project's own asset a second time. Other applications only ever get a copy.
	return context == NSDraggingContextOutsideApplication ? NSDragOperationCopy : NSDragOperationNone;
}

- (void)draggingSession:(NSDraggingSession*)session
	endedAtPoint:(NSPoint)screenPoint
	operation:(NSDragOperation)operation
{
	(void)session;
	(void)operation;
	// AppKit swallowed the button release. Without it SDL and ImGui keep the left button held.
	NSWindow* window = [NSApp windowWithWindowNumber:self.windowNumber];
	if (!window) {
		return;
	}
	const NSPoint location = [window convertPointFromScreen:screenPoint];
	NSEvent* release = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
		location:location
		modifierFlags:0
		timestamp:[[NSProcessInfo processInfo] systemUptime]
		windowNumber:self.windowNumber
		context:nil
		eventNumber:0
		clickCount:1
		pressure:0.0f];
	if (release) {
		[NSApp postEvent:release atStart:NO];
	}
}

- (BOOL)ignoreModifierKeysForDraggingSession:(NSDraggingSession*)session
{
	(void)session;
	return YES;
}

@end

namespace Funke::MacFileDrag {

	namespace {
		FunkeFileDragSource* DragSource()
		{
			static FunkeFileDragSource* s_Source = [[FunkeFileDragSource alloc] init];
			return s_Source;
		}

		NSWindow* FindSourceWindow()
		{
			if (NSWindow* window = [NSApp keyWindow]) {
				return window;
			}
			if (NSWindow* window = [NSApp mainWindow]) {
				return window;
			}
			for (NSWindow* window in [NSApp orderedWindows]) {
				if ([window isVisible] && [window contentView]) {
					return window;
				}
			}
			return nil;
		}
	}

	bool IsLeftMouseButtonDown()
	{
		return ([NSEvent pressedMouseButtons] & 1u) != 0;
	}

	void GetCursorScreenPosition(int& x, int& y)
	{
		const NSPoint location = [NSEvent mouseLocation];
		x = static_cast<int>(location.x);
		y = static_cast<int>(location.y);
	}

	bool IsCursorOverOwnWindow()
	{
		const NSInteger number = [NSWindow windowNumberAtPoint:[NSEvent mouseLocation] belowWindowWithWindowNumber:0];
		return number > 0 && [NSApp windowWithWindowNumber:number] != nil;
	}

	bool Begin(const std::vector<std::string>& absolutePaths)
	{
		@autoreleasepool {
			NSWindow* window = FindSourceWindow();
			NSView* view = window ? [window contentView] : nil;
			if (!view) {
				return false;
			}

			const NSPoint windowPoint = [window convertPointFromScreen:[NSEvent mouseLocation]];
			const NSPoint viewPoint = [view convertPoint:windowPoint fromView:nil];

			NSMutableArray<NSDraggingItem*>* items = [NSMutableArray arrayWithCapacity:absolutePaths.size()];
			const CGFloat iconSize = 48.0;
			CGFloat stackOffset = 0.0;
			for (const std::string& path : absolutePaths) {
				NSString* nativePath = [[NSString alloc] initWithBytes:path.data()
					length:path.size()
					encoding:NSUTF8StringEncoding];
				if (!nativePath) {
					continue;
				}
				NSURL* url = [NSURL fileURLWithPath:nativePath];
				if (!url) {
					continue;
				}

				NSDraggingItem* item = [[NSDraggingItem alloc] initWithPasteboardWriter:url];
				NSImage* icon = [[NSWorkspace sharedWorkspace] iconForFile:nativePath];
				const NSRect frame = NSMakeRect(viewPoint.x - iconSize * 0.5 + stackOffset,
					viewPoint.y - iconSize * 0.5 - stackOffset, iconSize, iconSize);
				[item setDraggingFrame:frame contents:icon];
				[items addObject:item];
				// A small fan keeps several files recognizable as a stack.
				if (stackOffset < 24.0) {
					stackOffset += 4.0;
				}
			}
			if ([items count] == 0) {
				return false;
			}

			// The button went down frames ago and the event queue has moved on, so AppKit gets a
			// drag event describing the cursor as it is now.
			NSEvent* dragEvent = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged
				location:windowPoint
				modifierFlags:0
				timestamp:[[NSProcessInfo processInfo] systemUptime]
				windowNumber:[window windowNumber]
				context:nil
				eventNumber:0
				clickCount:1
				pressure:1.0f];
			if (!dragEvent) {
				return false;
			}

			FunkeFileDragSource* source = DragSource();
			source.windowNumber = [window windowNumber];
			NSDraggingSession* session = [view beginDraggingSessionWithItems:items event:dragEvent source:source];
			if (!session) {
				return false;
			}
			session.animatesToStartingPositionsOnCancelOrFail = YES;
			session.draggingFormation = NSDraggingFormationStack;
			return true;
		}
	}

}
