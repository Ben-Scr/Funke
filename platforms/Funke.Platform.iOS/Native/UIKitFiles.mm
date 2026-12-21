// FileDialog on iOS and visionOS: UIDocumentPickerViewController for open, save and folder requests.
// Open copies the picked files into the app's tmp folder (asCopy), so C# reads them like any file. Save exports an
// empty placeholder with the suggested name (asCopy NO moves it to where the user chose) and hands back the new path
// for the game to write; folder hands back the folder's path. Both lie outside the sandbox: access stays open for the
// session and is remembered as a bookmark, which RestoreUIKitAccess reopens at the next launch, so stored paths keep
// working while the file or folder exists where it was.

#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "Core/FileDialog.hpp"
#include "Core/Log.hpp"

#include <string>
#include <vector>

using namespace Funke;

namespace {
	NSString* const k_BookmarksKey = @"FunkeFileDialogBookmarks";
	constexpr NSUInteger k_MaxBookmarks = 64;

	NSString* ToNSString(const std::string& value) {
		return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding] ?: @"";
	}

	std::string ToUtf8(NSURL* url) {
		const char* path = url.path.UTF8String;
		return path ? path : "";
	}

	// Paths of granted documents and folders -> bookmark data, oldest first.
	void Remember(NSURL* url) {
		NSError* error = nil;
		NSData* bookmark = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:&error];
		if (!bookmark) {
			FNK_CORE_WARN_TAG("Platform", "No bookmark for {}: {}", ToUtf8(url), error ? error.localizedDescription.UTF8String : "?");
			return;
		}
		NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
		NSMutableArray* entries = [NSMutableArray array];
		for (id entry in [defaults arrayForKey:k_BookmarksKey] ?: @[]) {
			if ([entry isKindOfClass:NSDictionary.class] && ![entry[@"path"] isEqual:url.path]) [entries addObject:entry];
		}
		[entries addObject:@{ @"path": url.path ?: @"", @"bookmark": bookmark }];
		while (entries.count > k_MaxBookmarks) [entries removeObjectAtIndex:0];
		[defaults setObject:entries forKey:k_BookmarksKey];
	}

	UIViewController* TopController() {
		UIWindow* window = nil;
		for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
			if (![scene isKindOfClass:UIWindowScene.class]) continue;
			UIWindowScene* windowScene = (UIWindowScene*)scene;
			window = windowScene.keyWindow ?: windowScene.windows.firstObject;
			if (window) break;
		}
		UIViewController* controller = window.rootViewController;
		while (controller.presentedViewController && !controller.presentedViewController.isBeingDismissed)
			controller = controller.presentedViewController;
		return controller;
	}

	NSArray<UTType*>* ContentTypes(const std::vector<Platform::FileFilter>& filters) {
		NSMutableArray<UTType*>* types = [NSMutableArray array];
		for (const auto& filter : filters) {
			if (filter.Pattern == "*") return @[ UTTypeItem ];
			for (NSString* extension in [ToNSString(filter.Pattern) componentsSeparatedByString:@";"]) {
				if (extension.length == 0) continue;
				UTType* type = [UTType typeWithFilenameExtension:extension];
				if (type && ![types containsObject:type]) [types addObject:type];
			}
		}
		return types.count ? types : @[ UTTypeItem ];
	}
}

@interface FunkeDocumentPickerDelegate : NSObject <UIDocumentPickerDelegate>
@property(nonatomic) uint64_t requestId;
@property(nonatomic) FileDialog::Kind kind;
// Save: the folder holding the placeholder that the export moves away.
@property(nonatomic, strong) NSURL* stagingFolder;
@end

static NSMutableDictionary<NSNumber*, FunkeDocumentPickerDelegate*>* s_Pickers;

@implementation FunkeDocumentPickerDelegate
- (void)finish:(FileDialog::Status)status paths:(std::vector<std::string>)paths {
	if (self.stagingFolder) [NSFileManager.defaultManager removeItemAtURL:self.stagingFolder error:nil];
	FileDialog::Complete(self.requestId, status, std::move(paths));
	[s_Pickers removeObjectForKey:@(self.requestId)];
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
	std::vector<std::string> paths;
	for (NSURL* url in urls) {
		if (self.kind != FileDialog::Kind::Open) {
			// Kept open for the whole session: the game writes the file or the folder's files later.
			[url startAccessingSecurityScopedResource];
			Remember(url);
		}
		paths.push_back(ToUtf8(url));
	}
	const FileDialog::Status status = paths.empty() ? FileDialog::Status::Canceled : FileDialog::Status::Picked;
	[self finish:status paths:std::move(paths)];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller {
	[self finish:FileDialog::Status::Canceled paths:std::vector<std::string>()];
}
@end

bool Funke::FileDialog::ShowUIKit(uint64_t requestId, const Request& request) {
	@autoreleasepool {
		UIViewController* parent = TopController();
		if (!parent) {
			FNK_CORE_WARN_TAG("Platform", "File dialog: no view controller to present from.");
			return false;
		}
		FunkeDocumentPickerDelegate* delegate = [FunkeDocumentPickerDelegate new];
		delegate.requestId = requestId;
		delegate.kind = request.Type;
		UIDocumentPickerViewController* picker = nil;
		NSURL* startFolder = nil;
		if (request.Type == Kind::Save) {
			NSString* name = ToNSString(request.DefaultPath).lastPathComponent;
			if (name.length == 0 || [name isEqualToString:@"/"]) name = @"file";
			NSString* folder = ToNSString(request.DefaultPath).stringByDeletingLastPathComponent;
			if (folder.length) startFolder = [NSURL fileURLWithPath:folder isDirectory:YES];
			NSURL* staging = [[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES]
				URLByAppendingPathComponent:[@"funke-save" stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
			NSError* error = nil;
			if (![NSFileManager.defaultManager createDirectoryAtURL:staging withIntermediateDirectories:YES attributes:nil error:&error]) {
				FNK_CORE_WARN_TAG("Platform", "File dialog: cannot stage the file: {}", error.localizedDescription.UTF8String);
				return false;
			}
			NSURL* placeholder = [staging URLByAppendingPathComponent:name isDirectory:NO];
			if (![[NSData data] writeToURL:placeholder options:NSDataWritingAtomic error:&error]) {
				FNK_CORE_WARN_TAG("Platform", "File dialog: cannot stage the file: {}", error.localizedDescription.UTF8String);
				[NSFileManager.defaultManager removeItemAtURL:staging error:nil];
				return false;
			}
			delegate.stagingFolder = staging;
			picker = [[UIDocumentPickerViewController alloc] initForExportingURLs:@[ placeholder ] asCopy:NO];
		}
		else if (request.Type == Kind::Folder) {
			picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ] asCopy:NO];
		}
		else {
			picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:ContentTypes(request.Filters) asCopy:YES];
			picker.allowsMultipleSelection = request.Multiple;
		}
		if (!startFolder && !request.DefaultPath.empty() && request.Type != Kind::Save)
			startFolder = [NSURL fileURLWithPath:ToNSString(request.DefaultPath) isDirectory:YES];
		if (startFolder) picker.directoryURL = startFolder;
		picker.shouldShowFileExtensions = YES;
		if (!request.Title.empty()) picker.title = ToNSString(request.Title);
		picker.delegate = delegate;
		picker.modalPresentationStyle = UIModalPresentationFormSheet;
		if (!s_Pickers) s_Pickers = [NSMutableDictionary dictionary];
		s_Pickers[@(requestId)] = delegate; // the picker holds its delegate weakly
		[parent presentViewController:picker animated:YES completion:nil];
		return true;
	}
}

void Funke::FileDialog::RestoreUIKitAccess() {
	@autoreleasepool {
		NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
		NSArray* stored = [defaults arrayForKey:k_BookmarksKey];
		if (!stored.count) return;
		NSMutableArray* kept = [NSMutableArray array];
		for (id entry in stored) {
			if (![entry isKindOfClass:NSDictionary.class] || ![entry[@"bookmark"] isKindOfClass:NSData.class]) continue;
			BOOL stale = NO;
			NSError* error = nil;
			NSURL* url = [NSURL URLByResolvingBookmarkData:entry[@"bookmark"] options:0 relativeToURL:nil
				bookmarkDataIsStale:&stale error:&error];
			if (!url) continue; // deleted, or the user's provider is gone: forget it
			[url startAccessingSecurityScopedResource];
			NSData* bookmark = entry[@"bookmark"];
			if (stale) bookmark = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil] ?: bookmark;
			[kept addObject:@{ @"path": url.path ?: @"", @"bookmark": bookmark }];
		}
		[defaults setObject:kept forKey:k_BookmarksKey];
	}
}
