#pragma once

namespace xr_support {
// Optional synchronous observer; engine-only harnesses need no report service.
inline void (*session_log_opened)(const char*) = nullptr;
void begin_session();
void end_session();
}

#ifdef __OBJC__
#import <Foundation/Foundation.h>
namespace xr_support {
NSString* write_session(NSString* root, NSDictionary* identity, NSDictionary* evidence, NSString** error);
bool attach_log(NSString* session, NSString* log, NSString** error);
bool matches_crash(NSDictionary* session, NSDictionary* crash);
NSDictionary* capture_evidence();
NSString* collect(NSString* sessions, NSString* diagnostics, NSString* output, NSString** error,
    NSDictionary* currentEvidence = nil);
}
#endif
