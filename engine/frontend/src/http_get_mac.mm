#import <Foundation/Foundation.h>

#include <cstddef>
#include <string>

#include "http_get.hpp"

namespace ntr {

bool http_available() { return true; }

int http_get(const std::string& url, std::string& body) {
    body.clear();
    @autoreleasepool {
        NSString* ns_url = [NSString stringWithUTF8String:url.c_str()];
        NSURL* parsed = ns_url ? [NSURL URLWithString:ns_url] : nil;
        if (!parsed) return 0;

        NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:parsed];
        req.timeoutInterval = 15.0;
        [req setValue:@"PhantomTracks/1.0" forHTTPHeaderField:@"User-Agent"];

        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block int status = 0;
        __block NSData* result_data = nil;

        NSURLSessionDataTask* task =
            [[NSURLSession sharedSession] dataTaskWithRequest:req
                                            completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                                                if (!error && [response isKindOfClass:[NSHTTPURLResponse class]]) {
                                                    status = int(((NSHTTPURLResponse*)response).statusCode);
                                                    result_data = data;
                                                }
                                                dispatch_semaphore_signal(sem);
                                            }];
        [task resume];
        const dispatch_time_t deadline = dispatch_time(DISPATCH_TIME_NOW, 16LL * NSEC_PER_SEC);
        if (dispatch_semaphore_wait(sem, deadline) != 0) {
            [task cancel];
            return 0;
        }
        constexpr NSUInteger kMaxBytes = 16u << 20;
        if (result_data && result_data.length <= kMaxBytes) {
            body.assign(static_cast<const char*>(result_data.bytes), size_t(result_data.length));
        }
        return status;
    }
}

}  // namespace ntr
