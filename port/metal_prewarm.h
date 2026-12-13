// Translate and compile previous runs' HLSL off the render thread. A draw
// can only reuse a function for this device, stage and exact fresh HLSL.
// Missing, obsolete and unfinished entries all take the normal compile path.
#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>

static NSMutableDictionary<NSData*, id<MTLFunction>>* buzz_ready;
static NSURL* buzz_warm_dir;
static dispatch_queue_t buzz_warm_queue;
static NSUInteger buzz_warm_files, buzz_warm_bytes; // serial queue only
enum { BUZZ_WARM_FILES = 384, BUZZ_WARM_BYTES = 24 * 1024 * 1024 };

static NSString* buzz_warm_name(NSData* data)
{
    u64 key = fnv1a64(data.bytes, (u32)data.length, 1469598103934665603ull);
    return [NSString stringWithFormat:@"%016llx.hlsl", (unsigned long long)key];
}

static NSData* buzz_warm_key(const char* hlsl, int stage)
{
    const uint8_t tag = (uint8_t)stage;
    const size_t n = strlen(hlsl) + 1;
    if (n > sizeof s_hlsl) return nil;
    NSMutableData* data = [NSMutableData dataWithBytes:&tag length:1];
    [data appendBytes:hlsl length:n];
    return data;
}

// Called only after a successful foreground translation, so the translator's
// process-wide initialization has finished before the worker can enter it.
static void buzz_warm_start(id<MTLDevice> device)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char* setting = getenv("BUZZ_METAL_PREWARM");
        if ((setting && strcmp(setting, "1")) || getenv("PS3RECOMP_METAL_SHADER_DUMP")) return;
        NSFileManager* fm = NSFileManager.defaultManager;
        NSURL* base = [fm URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
        NSURL* dir = [base URLByAppendingPathComponent:@"BuzzQuizWorld/Metal-HLSL-v1" isDirectory:YES];
        if (!dir || ![fm createDirectoryAtURL:dir withIntermediateDirectories:YES
                                   attributes:nil error:NULL]) return;
        buzz_warm_dir = dir;
        buzz_ready = [NSMutableDictionary new];
        buzz_warm_queue = dispatch_queue_create("buzz.metal.warm",
            dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
        dispatch_async(buzz_warm_queue, ^{
            NSArray* keys = @[NSURLIsRegularFileKey, NSURLFileSizeKey, NSURLIsSymbolicLinkKey];
            NSUInteger ready = 0;
            NSMutableData* scratch = [NSMutableData dataWithLength:sizeof s_msl];
            if (!scratch) return;
            for (NSURL* url in [fm enumeratorAtURL:dir includingPropertiesForKeys:keys
                              options:NSDirectoryEnumerationSkipsSubdirectoryDescendants |
                                      NSDirectoryEnumerationSkipsHiddenFiles errorHandler:nil]) {
                @autoreleasepool {
                    if (buzz_warm_files >= BUZZ_WARM_FILES) break;
                    if (![url.pathExtension isEqualToString:@"hlsl"]) continue;
                    NSDictionary* values = [url resourceValuesForKeys:keys error:NULL];
                    NSUInteger n = [values[NSURLFileSizeKey] unsignedIntegerValue];
                    if (![values[NSURLIsRegularFileKey] boolValue] || [values[NSURLIsSymbolicLinkKey] boolValue]
                        || n < 3 || n > sizeof s_hlsl + 1 || buzz_warm_bytes + n > BUZZ_WARM_BYTES) continue;
                    ++buzz_warm_files;
                    buzz_warm_bytes += n;
                    NSData* data = [NSData dataWithContentsOfURL:url];
                    if (data.length != n || ![url.lastPathComponent isEqualToString:buzz_warm_name(data)]) continue;
                    const uint8_t* bytes = data.bytes;
                    if ((bytes[0] != RSX_SHADER_STAGE_VERTEX && bytes[0] != RSX_SHADER_STAGE_FRAGMENT) ||
                        bytes[n-1] || memchr(bytes + 1, 0, n - 2)) continue;
                    char log[1024];
                    if (rsx_hlsl_to_msl((const char*)bytes + 1, bytes[0], scratch.mutableBytes,
                                        sizeof s_msl, log, sizeof log)) continue;
                    NSString* source = [NSString stringWithUTF8String:scratch.bytes];
                    if (!source) continue;
                    id<MTLLibrary> lib = [device newLibraryWithSource:source options:guest_compile_options() error:NULL];
                    id<MTLFunction> fn = [lib newFunctionWithName:@"main0"];
                    if (fn) {
                        @synchronized (buzz_ready) { buzz_ready[data] = fn; }
                        ++ready;
                    }
                }
            }
            fprintf(stderr, "[metal-warm] prepared %lu functions\n", (unsigned long)ready);
        });
    });
}

static id<MTLFunction> buzz_warm_take(NSData* data, id<MTLDevice> device)
{
    id<MTLFunction> fn;
    @synchronized (buzz_ready) {
        fn = buzz_ready[data];
        if (fn) [buzz_ready removeObjectForKey:data];
    }
    if (!fn || fn.device != device) return nil;
    static unsigned hits;
    if (++hits == 1 || !(hits % 10)) fprintf(stderr, "[metal-warm] hits=%u\n", hits);
    return fn;
}

static void buzz_warm_store(NSData* data)
{
    dispatch_async(buzz_warm_queue, ^{
        @autoreleasepool {
            if (buzz_warm_files >= BUZZ_WARM_FILES || buzz_warm_bytes + data.length > BUZZ_WARM_BYTES) return;
            NSURL* url = [buzz_warm_dir URLByAppendingPathComponent:buzz_warm_name(data)];
            if ([NSFileManager.defaultManager fileExistsAtPath:url.path]) return;
            if ([data writeToURL:url options:NSDataWritingAtomic error:NULL]) {
                ++buzz_warm_files;
                buzz_warm_bytes += data.length;
            }
        }
    });
}
