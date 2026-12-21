// SPDX-License-Identifier: LGPL-3.0-or-later
/* iOS start-up help (startup.h). The folder picker and the copy adapt
 * isle-portable's ISLE/ios/filepicker.mm (LGPL-3.0). */
#include "platform/native/ios/startup.h"

#include <SDL3/SDL.h>

#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <cstdio>
#include <string>

@interface LrrFolderPickerDelegate : NSObject <UIDocumentPickerDelegate>
@property(nonatomic, strong) NSURL* pickedURL;
@property(nonatomic) BOOL done;
@end

@implementation LrrFolderPickerDelegate

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    self.pickedURL = urls.firstObject;
    self.done = YES;
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller
{
    self.done = YES;
}

@end

namespace {

FILE* g_logFile = NULL;
SDL_LogOutputFunction g_previousLog = NULL;
void* g_previousLogData = NULL;

void SDLCALL LogToFile(void* p_userdata, int p_category, SDL_LogPriority p_priority, const char* p_message)
{
    if (g_logFile != NULL) {
        fprintf(g_logFile, "%s\n", p_message);
        fflush(g_logFile);
    }
    if (g_previousLog != NULL) {
        g_previousLog(g_previousLogData, p_category, p_priority, p_message);
    }
}

NSString* LowerName(NSURL* p_url)
{
    return p_url.lastPathComponent.lowercaseString;
}

/* The game asks for LegoRR0.wad and a Data folder, in any letter case. */
bool HasGameFiles(NSURL* p_dir)
{
    NSArray<NSURL*>* items = [[NSFileManager defaultManager] contentsOfDirectoryAtURL:p_dir
                                                           includingPropertiesForKeys:nil
                                                                              options:0
                                                                                error:nil];
    for (NSURL* item in items) {
        NSString* name = LowerName(item);
        if ([name isEqualToString:@"legorr0.wad"] || [name isEqualToString:@"data"]) {
            return true;
        }
    }
    return false;
}


/* Shows the system folder picker over a temporary window, and waits. */
NSURL* ShowFolderPicker()
{
    SDL_Window* window = SDL_CreateWindow("LRR Portable", 0, 0, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (window == NULL) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "No window for the folder picker: %s", SDL_GetError());
        return nil;
    }
    UIWindow* uiwindow =
        (__bridge UIWindow*) SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIViewController* rootVC = uiwindow.rootViewController;
    if (rootVC == nil) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "No root view controller to present the folder picker");
        SDL_DestroyWindow(window);
        return nil;
    }

    LrrFolderPickerDelegate* delegate = [[LrrFolderPickerDelegate alloc] init];
    UIDocumentPickerViewController* picker =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ]];
    picker.delegate = delegate;
    picker.allowsMultipleSelection = NO;
    [rootVC presentViewController:picker animated:YES completion:nil];

    while (!delegate.done) {
        [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
    }

    NSURL* picked = delegate.pickedURL;
    if (picked != nil) {
        // Copying happens under this window, so keep the access it grants
        // until the caller has finished with the folder.
        [picked startAccessingSecurityScopedResource];
    }
    SDL_DestroyWindow(window);
    return picked;
}

bool CopyDirectory(NSURL* p_source, NSURL* p_dest)
{
    NSFileManager* fm = [NSFileManager defaultManager];
    NSError* error = nil;
    if (![fm createDirectoryAtURL:p_dest withIntermediateDirectories:YES attributes:nil error:&error]) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot create \"%s\": %s", p_dest.path.UTF8String,
                     error.localizedDescription.UTF8String);
        return false;
    }
    NSArray<NSURL*>* items = [fm contentsOfDirectoryAtURL:p_source
                               includingPropertiesForKeys:@[ NSURLIsDirectoryKey, NSURLFileSizeKey ]
                                                  options:NSDirectoryEnumerationSkipsHiddenFiles
                                                    error:&error];
    if (items == nil) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot read \"%s\": %s", p_source.path.UTF8String,
                     error.localizedDescription.UTF8String);
        return false;
    }
    for (NSURL* item in items) {
        NSNumber* isDirectory = nil;
        NSNumber* size = nil;
        [item getResourceValue:&isDirectory forKey:NSURLIsDirectoryKey error:nil];
        [item getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
        NSURL* dest = [p_dest URLByAppendingPathComponent:item.lastPathComponent];
        if (isDirectory.boolValue) {
            if (!CopyDirectory(item, dest)) {
                return false;
            }
            continue;
        }
        // A copy that an earlier try finished is left as it is.
        NSNumber* destSize = nil;
        [dest getResourceValue:&destSize forKey:NSURLFileSizeKey error:nil];
        if (destSize != nil && size != nil && [destSize isEqualToNumber:size]) {
            continue;
        }
        [fm removeItemAtURL:dest error:nil];
        if (![fm copyItemAtURL:item toURL:dest error:&error]) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot copy \"%s\": %s", item.path.UTF8String,
                         error.localizedDescription.UTF8String);
            return false;
        }
        SDL_Log("Copied %s", item.lastPathComponent.UTF8String);
    }
    return true;
}

/* The folder itself, or the one folder inside it, that holds the game. */
NSURL* FindGameRoot(NSURL* p_picked)
{
    if (HasGameFiles(p_picked)) {
        return p_picked;
    }
    NSArray<NSURL*>* items = [[NSFileManager defaultManager] contentsOfDirectoryAtURL:p_picked
                                                           includingPropertiesForKeys:@[ NSURLIsDirectoryKey ]
                                                                              options:NSDirectoryEnumerationSkipsHiddenFiles
                                                                                error:nil];
    for (NSURL* item in items) {
        NSNumber* isDirectory = nil;
        [item getResourceValue:&isDirectory forKey:NSURLIsDirectoryKey error:nil];
        if (isDirectory.boolValue && HasGameFiles(item)) {
            return item;
        }
    }
    return nil;
}

} // namespace

void IOS_StartLogFile(void)
{
    const char* documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    if (documents == NULL) {
        return;
    }
    std::string path = std::string(documents) + "LegoRR.log";
    g_logFile = fopen(path.c_str(), "w");
    if (g_logFile == NULL) {
        return;
    }
    SDL_GetLogOutputFunction(&g_previousLog, &g_previousLogData);
    SDL_SetLogOutputFunction(LogToFile, NULL);
}

bool IOS_EnsureGameFiles(const char* diskPath)
{
    @autoreleasepool {
        std::string destPath = diskPath != NULL ? diskPath : SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
        NSURL* dest = [NSURL fileURLWithPath:@(destPath.c_str()) isDirectory:YES];

        while (!HasGameFiles(dest)) {
            SDL_Log("No game data in \"%s\"", destPath.c_str());
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Select folder"},
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
            };
            const SDL_MessageBoxData box = {
                SDL_MESSAGEBOX_INFORMATION,
                NULL,
                "LRR Portable",
                "LEGO Rock Raiders' game files were not found.\n\n"
                "This app needs your own copy of the PC game: LegoRR0.wad, LegoRR1.wad and the Data folder. "
                "Choose the folder that holds them and they will be copied into this app (the screen stays "
                "black while it copies, which can take a few minutes), or quit and copy them into this app's "
                "folder in the Files app yourself.",
                SDL_arraysize(buttons),
                buttons,
                NULL};
            int button = 0;
            if (!SDL_ShowMessageBox(&box, &button) || button != 1) {
                return false;
            }

            NSURL* picked = ShowFolderPicker();
            if (picked == nil) {
                continue;
            }
            NSURL* root = FindGameRoot(picked);
            bool copied = root != nil && CopyDirectory(root, dest);
            [picked stopAccessingSecurityScopedResource];
            if (!copied) {
                SDL_ShowSimpleMessageBox(
                    SDL_MESSAGEBOX_ERROR, "LRR Portable",
                    root == nil ? "That folder does not hold LegoRR0.wad or a Data folder."
                                : "The game files could not be copied. LegoRR.log in this app's folder says why.",
                    NULL);
            }
        }
    }
    return true;
}
