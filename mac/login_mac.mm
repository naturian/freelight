// SPDX-License-Identifier: MIT
#include "login_mac.h"

#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>

namespace {
NSString* const kId = @"io.github.naturian.freelight";

NSURL* Agent() {
  const char* home = getenv("HOME");  // as SetAutostart does it
  NSString* dir = [NSString stringWithUTF8String:home ? home : "/tmp"];
  return [NSURL fileURLWithPath:[dir stringByAppendingFormat:@"/Library/LaunchAgents/%@.plist", kId]];
}

// An app that was downloaded and never moved runs from a hidden copy at a new place each time.
bool Translocated() { return [NSBundle.mainBundle.bundlePath containsString:@"/AppTranslocation/"]; }

bool g_refused = false;
}  // namespace

bool LoginEnabled() { return AutostartEnabled(); }

bool SetLogin(bool on) {
  g_refused = on && Translocated();
  if (g_refused) return false;
  SetAutostart(on);
  if (!on) return !AutostartEnabled();
  NSMutableDictionary* d = [NSDictionary dictionaryWithContentsOfURL:Agent() error:nil].mutableCopy;
  if (!d) return false;
  d[@"AssociatedBundleIdentifiers"] = kId;  // System Settings shows our name and icon, not "unidentified"
  d[@"ProcessType"] = @"Interactive";       // else launchd slows us down like a job in the background
  return [d writeToURL:Agent() error:nil];
}

std::wstring LoginNote() {
  if (g_refused)
    return Tr(L"First move Freelight to the Applications folder", L"Zieh Freelight erst in den Ordner „Programme“");
  if (!AutostartEnabled()) return L"";
  if (@available(macOS 13.0, *))
    if ([SMAppService statusForLegacyURL:Agent()] == SMAppServiceStatusRequiresApproval)
      return Tr(L"Switched off in System Settings under Login Items",
                L"In den Systemeinstellungen unter „Anmeldeobjekte“ ausgeschaltet");
  return L"";
}

void RefreshLogin() {
  if (!AutostartEnabled() || Translocated()) return;
  NSDictionary* d = [NSDictionary dictionaryWithContentsOfURL:Agent() error:nil];
  NSArray* args = [d[@"ProgramArguments"] isKindOfClass:NSArray.class] ? d[@"ProgramArguments"] : nil;
  NSString* exe = [args.firstObject isKindOfClass:NSString.class] ? args.firstObject : nil;
  // Another copy that is still there stays the one the user has chosen.
  if (exe && d[@"ProcessType"] && [NSFileManager.defaultManager isExecutableFileAtPath:exe]) return;
  if (exe && [NSFileManager.defaultManager isExecutableFileAtPath:exe] &&
      ![exe isEqual:NSBundle.mainBundle.executablePath.stringByResolvingSymlinksInPath])
    return;
  Log("app: writing the entry for starting at login again");
  SetLogin(true);
}
