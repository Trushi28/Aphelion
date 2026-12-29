#include "cocoa.h"

static int g_failed, g_checks;
static void check(int good, const char *what, int line) {
    ++g_checks;
    if (good) return;
    ++g_failed;
    printf("FAIL line %d: %s\n", line, what);
}
#define CHECK(...) check((__VA_ARGS__) != 0, #__VA_ARGS__, __LINE__)
static void same(id a, NSString *b, int line) {
    NSString *s = [a description];
    ++g_checks;
    if ([s isEqualToString:b]) return;
    ++g_failed;
    printf("FAIL line %d: \"%s\" instead of \"%s\"\n", line, s ? s.UTF8String : "(nothing)", b.UTF8String);
}
#define SAME(A, B) same(A, B, __LINE__)

@protocol Speaker <NSObject>
- (NSString *)speak;
@end
@interface Animal : NSObject <Speaker>
@property(nonatomic, copy) NSString *name;
@property(nonatomic) int legs;
@property(nonatomic) double weight;
@property(nonatomic) NSRect place;
@property(nonatomic, weak) Animal *friend;
@property(nonatomic, strong) NSMutableArray *things;
+ (int)alive;
@end
static int g_alive, g_woken, g_loaded;
@implementation Animal
+ (void)load { ++g_loaded; }
+ (void)initialize { ++g_woken; }
+ (int)alive { return g_alive; }
- (instancetype)init {
    if ((self = [super init])) {
        ++g_alive;
        _legs = 4;
        _things = [NSMutableArray array];
    }
    return self;
}
- (void)dealloc { --g_alive; }
- (NSString *)speak { return [NSString stringWithFormat:@"%@ on %d legs", self.name, self.legs]; }
- (NSRect)grown:(CGFloat)by with:(int)n and:(float)f { return NSMakeRect(_place.origin.x - by, _place.origin.y - by, _place.size.width + by * n, _place.size.height + by * f); }
@end
@interface Bird : Animal { int wings; }
@end
@implementation Bird
- (instancetype)init {
    if ((self = [super init])) wings = self.legs = 2;
    return self;
}
- (NSString *)speak { return [[super speak] stringByAppendingFormat:@" and %d wings", wings]; }
- (NSRect)grown:(CGFloat)by with:(int)n and:(float)f {
    NSRect r = [super grown:by with:n and:f];
    r.size.width += wings;
    return r;
}
@end
@interface Animal (Extra)
- (NSComparisonResult)byName:(Animal *)o;
@end
@implementation Animal (Extra)
+ (void)load { g_loaded += 10; }
- (NSComparisonResult)byName:(Animal *)o { return [self.name compare:o.name]; }
@end

@interface Echo : NSObject
@property(strong) NSMutableArray *heard;
@property(strong) id other;
@end
@implementation Echo
- (id)forwardingTargetForSelector:(SEL)name { return name == @selector(uppercaseString) ? @"passed on" : nil; }
- (NSMethodSignature *)methodSignatureForSelector:(SEL)name {
    NSString *s = NSStringFromSelector(name);
    if ([s isEqualToString:@"add:to:with:"]) return [NSMethodSignature signatureWithObjCTypes:"d@:id@"];
    if ([s isEqualToString:@"grown:with:and:"]) return [NSMethodSignature signatureWithObjCTypes:"{CGRect={CGPoint=dd}{CGSize=dd}}@:dif"];
    return [super methodSignatureForSelector:name];
}
- (void)forwardInvocation:(NSInvocation *)call {
    if (!self.heard) self.heard = [NSMutableArray array];
    [self.heard addObject:NSStringFromSelector(call.selector)];
    if (self.other) return [call invokeWithTarget:self.other];
    int a;
    double b, sum;
    __unsafe_unretained NSString *c;
    [call getArgument:&a atIndex:2];
    [call getArgument:&b atIndex:3];
    [call getArgument:&c atIndex:4];
    sum = a + b + c.length;
    [call setReturnValue:&sum];
}
@end
@interface NSObject (Unknown)
- (double)add:(int)a to:(double)b with:(NSString *)c;
- (NSRect)grown:(CGFloat)by with:(int)n and:(float)f;
- (void)nobodyKnowsThis;
@end

static void messages(void) {
    CHECK(g_loaded == 11);
    CHECK(g_woken == 0);
    @autoreleasepool {
        Animal *a = [[Animal alloc] init];
        a.name = @"Bear";
        SAME([a speak], @"Bear on 4 legs");
        Bird *b = [Bird new];
        b.name = @"Owl";
        SAME([b speak], @"Owl on 2 legs and 2 wings");
        CHECK([Animal alive] == 2);
        CHECK([b isKindOfClass:[Animal class]] && ![a isKindOfClass:[Bird class]] && [a isMemberOfClass:[Animal class]]);
        CHECK([b conformsToProtocol:@protocol(Speaker)] && [b respondsToSelector:@selector(byName:)] && ![b respondsToSelector:@selector(nobodyKnowsThis)]);
        CHECK([a byName:b] == NSOrderedAscending);
        SAME(NSStringFromClass([b class]), @"Bird");
        CHECK(NSClassFromString(@"Animal") == [Animal class] && !NSClassFromString(@"Nobody"));
        b.place = NSMakeRect(10, 20, 30, 40);
        NSRect r = [b grown:1.5 with:2 and:3];
        CHECK(r.origin.x == 8.5 && r.origin.y == 18.5 && r.size.width == 35 && r.size.height == 44.5);
        Animal *none = nil;
        CHECK([none legs] == 0 && [none weight] == 0 && [none grown:1 with:1 and:1].size.width == 0);
        a.friend = b;
        CHECK(a.friend == b);
        b = nil;
        CHECK([Animal alive] == 1);
        CHECK(a.friend == nil);
        CHECK([[a performSelector:@selector(name)] isEqualToString:@"Bear"]);
    }
    CHECK([Animal alive] == 0);
    CHECK(g_woken == 2);
}

static void forwarding(void) {
    Echo *e = [Echo new];
    SAME([(id)e uppercaseString], @"PASSED ON");
    CHECK([e add:3 to:4.5 with:@"four"] == 11.5);
    Bird *b = [Bird new];
    b.place = NSMakeRect(1, 2, 3, 4);
    e.other = b;
    NSRect r = [e grown:1 with:2 and:3];
    CHECK(r.origin.x == 0 && r.origin.y == 1 && r.size.width == 7 && r.size.height == 7);
    SAME([e.heard componentsJoinedByString:@" "], @"add:to:with: grown:with:and:");
    NSInvocation *call = [NSInvocation invocationWithMethodSignature:[@"" methodSignatureForSelector:@selector(substringFromIndex:)]];
    NSUInteger from = 3;
    __unsafe_unretained NSString *back;
    call.selector = @selector(substringFromIndex:);
    [call setArgument:&from atIndex:2];
    [call invokeWithTarget:@"abcdef"];
    [call getReturnValue:&back];
    SAME(back, @"def");
}

static NSString *deep(int n, id what) {
    @try {
        if (n) return deep(n - 1, what);
        @throw what;
    } @finally {
        ++g_checks;
    }
    return nil;
}
static void exceptions(void) {
    NSMutableArray *seen = [NSMutableArray array];
    for (int i = 0; i < 4; ++i) {
        @try {
            if (i == 0) deep(5, [NSException exceptionWithName:@"Mine" reason:@"because" userInfo:@{ @"a" : @1 }]);
            if (i == 1) deep(3, @"a string");
            if (i == 2) (void)@[ @1 ][3];
            if (i == 3) [[NSObject new] nobodyKnowsThis];
        } @catch (NSException *e) {
            [seen addObject:e.name];
        } @catch (NSString *s) {
            [seen addObject:s];
        } @finally {
            [seen addObject:@(i)];
        }
    }
    SAME([seen componentsJoinedByString:@","], @"Mine,0,a string,1,NSRangeException,2,NSInvalidArgumentException,3");
    int through = 0;
    @try {
        [@[ @3, @1, @2 ] sortedArrayUsingComparator:^NSComparisonResult(id a, id b) {
            (void)a, (void)b;
            [NSException raise:NSGenericException format:@"no %d order", 7];
            return NSOrderedSame;
        }];
    } @catch (NSException *e) {
        SAME(e.reason, @"no 7 order");
        ++through;
        @try {
            @throw;
        } @catch (id again) {
            CHECK(again == e);
            ++through;
        }
    }
    CHECK(through == 2);
    @try {
        @synchronized(seen) {
            [@"abc" substringFromIndex:4];
        }
    } @catch (...) {
        ++through;
    }
    CHECK(through == 3);
}

static void (^stepper(Animal *a))(void) { return ^{ a.legs++; }; }
static void blocks(void) {
    __block int count = 0;
    NSMutableArray *list = [NSMutableArray array];
    for (int i = 0; i < 3; ++i) [list addObject:[^{ return count += i; } copy]];
    for (int (^b)(void) in list) b();
    CHECK(count == 3);
    Animal *a = [Animal new];
    __weak Animal *w = a;
    void (^keeps)(void) = stepper(a);
    keeps();
    CHECK(w.legs == 5);
    a = nil;
    keeps = nil;
    CHECK(w == nil);
}

static void texts(void) {
    NSString *s = @"Grüße aus der Welt";
    CHECK(s.length == 18 && [s characterAtIndex:2] == 0xFC);
    CHECK(strlen(s.UTF8String) == 20);
    SAME(s.uppercaseString, @"GRÜSSE AUS DER WELT");
    SAME([s substringWithRange:NSMakeRange(6, 3)], @"aus");
    CHECK([s rangeOfString:@"WELT" options:NSCaseInsensitiveSearch].location == 14 && [s rangeOfString:@"x"].location == NSNotFound);
    SAME([s stringByReplacingOccurrencesOfString:@"e" withString:@"--"], @"Grüß-- aus d--r W--lt");
    SAME(([NSString stringWithFormat:@"%@|%5d|%-4s|%.2f|%x|%C|%%|%@", @"a", 42, "bc", 3.14159, 255, (unichar)0x20AC, nil]), @"a|   42|bc  |3.14|ff|€|%|(null)");
    SAME(([NSString stringWithFormat:@"%2$@ %1$@", @"world", @"hello"]), @"hello world");
    CHECK([@"12 apples" intValue] == 12 && [@"-3.5e2x" doubleValue] == -350 && [@"yes" boolValue]);
    CHECK([@"file10" compare:@"file9" options:NSNumericSearch] == NSOrderedDescending && [@"file10" compare:@"file9"] == NSOrderedAscending);
    CHECK([@"abc" isEqual:[NSMutableString stringWithFormat:@"a%@", @"bc"]] && [@"abc" hash] == [[NSString stringWithUTF8String:"abc"] hash]);
    SAME([@"  trim me \n" stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]], @"trim me");
    SAME([[@"a, b, c" componentsSeparatedByString:@", "] componentsJoinedByString:@"-"], @"a-b-c");
    SAME(@"/usr/share/a.tar.gz".lastPathComponent, @"a.tar.gz");
    SAME(@"/usr/share/a.tar.gz".pathExtension, @"gz");
    SAME(@"/usr/share/a.txt".stringByDeletingPathExtension, @"/usr/share/a");
    SAME(@"/usr/share/a.txt".stringByDeletingLastPathComponent, @"/usr/share");
    SAME([@"/usr/" stringByAppendingPathComponent:@"lib"], @"/usr/lib");
    CHECK([@"prefix" hasPrefix:@"pre"] && [@"suffix" hasSuffix:@"fix"] && ![@"a" hasSuffix:@"ba"]);
    NSMutableString *m = [NSMutableString stringWithCapacity:4];
    for (int i = 0; i < 5; ++i) [m appendFormat:@"%d", i];
    [m insertString:@"<>" atIndex:2];
    [m deleteCharactersInRange:NSMakeRange(0, 1)];
    [m replaceCharactersInRange:NSMakeRange(m.length - 1, 1) withString:@"end"];
    SAME(m, @"1<>23end");
    SAME(@"the quick-brown fox".capitalizedString, @"The Quick-Brown Fox");
    NSString *smile = @"a😀b";
    CHECK(smile.length == 4 && [smile characterAtIndex:1] == 0xD83D && strlen(smile.UTF8String) == 6);
    SAME([[NSString alloc] initWithData:[smile dataUsingEncoding:NSUTF16LittleEndianStringEncoding] encoding:NSUTF16LittleEndianStringEncoding], smile);
    CHECK([smile dataUsingEncoding:NSASCIIStringEncoding] == nil);
}

static void lists(void) {
    NSArray *a = @[ @"pear", @"apple", @"fig" ];
    SAME([[a sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@" "], @"apple fig pear");
    CHECK([a indexOfObject:@"fig"] == 2 && [a containsObject:@"pear"] && ![a containsObject:@"x"]);
    CHECK([a isEqual:@[ @"pear", @"apple", @"fig" ]]);
    int n = 0;
    for (NSString *s in a) n += s.length;
    CHECK(n == 12);
    n = 0;
    for (NSString *s in [a reverseObjectEnumerator]) n = n * 10 + (int)s.length;
    CHECK(n == 354);
    SAME(a, @"(\n    pear,\n    apple,\n    fig\n)");
    NSMutableDictionary *d = [NSMutableDictionary dictionary];
    for (int i = 0; i < 500; ++i) d[@(i)] = [NSString stringWithFormat:@"v%d", i];
    for (int i = 0; i < 500; i += 2) [d removeObjectForKey:@(i)];
    CHECK(d.count == 250 && !d[@4]);
    SAME(d[@499], @"v499");
    long sum = 0;
    for (NSNumber *k in d) sum += k.integerValue;
    CHECK(sum == 62500);
    SAME((@{ @"b" : @[ @1, @2.5 ], @"a" : @"x y" }), @"{\n    a = \"x y\";\n    b =     (\n        1,\n        \"2.5\"\n    );\n}");
    NSMutableArray *m = [NSMutableArray array];
    for (int i = 0; i < 100; ++i) [m addObject:@((i * 37) % 100)];
    [m sortUsingComparator:^NSComparisonResult(NSNumber *x, NSNumber *y) { return [y compare:x]; }];
    CHECK([m[0] intValue] == 99 && [m[99] intValue] == 0);
    [m removeObject:@50];
    [m exchangeObjectAtIndex:0 withObjectAtIndex:1];
    CHECK(m.count == 99 && [m.firstObject intValue] == 98);
    @try {
        for (id x in m) [m addObject:x];
        CHECK(!"a list that changes on the way");
    } @catch (NSException *e) {
        SAME(e.name, NSGenericException);
    }
    CHECK([NSSet setWithObjects:@1, @2, @1, nil].count == 2);
    NSMutableIndexSet *s = [[NSMutableIndexSet alloc] init];
    [s addIndexesInRange:NSMakeRange(3, 5)];
    [s removeIndex:5];
    [s addIndex:9];
    CHECK(s.count == 5 && s.firstIndex == 3 && s.lastIndex == 9 && [s containsIndex:6] && ![s containsIndex:5]);
    NSMutableArray *zoo = [NSMutableArray array];
    for (NSString *name in a) {
        Animal *x = [Animal new];
        x.name = name;
        x.legs = (int)name.length;
        [zoo addObject:x];
    }
    [zoo sortUsingSelector:@selector(byName:)];
    SAME([[zoo valueForKey:@"name"] componentsJoinedByString:@" "], @"apple fig pear");
    SAME([zoo valueForKeyPath:@"@sum.legs"], @"12");
    SAME([[[zoo sortedArrayUsingDescriptors:@[ [NSSortDescriptor sortDescriptorWithKey:@"legs" ascending:NO] ]] valueForKey:@"legs"] componentsJoinedByString:@" "], @"5 4 3");
}

static void values(void) {
    SAME(@(0.1), @"0.1");
    SAME(@(1.0 / 3), @"0.3333333333333333");
    SAME(@(1e20), @"1e+20");
    SAME(@(-7), @"-7");
    SAME(@(~0UL), @"18446744073709551615");
    SAME(@YES, @"1");
    CHECK([@1 isEqual:@1.0] && [@1 hash] == [@1.0 hash] && [@2 compare:@1.5] == NSOrderedDescending);
    CHECK([NSNull null] == [NSNull null]);
    Animal *a = [Animal new];
    [a setValue:@6 forKey:@"legs"];
    [a setValue:@2.5 forKey:@"weight"];
    [a setValue:[NSValue valueWithRect:NSMakeRect(1, 2, 3, 4)] forKey:@"place"];
    CHECK(a.legs == 6 && a.weight == 2.5 && a.place.size.height == 4);
    SAME([a valueForKey:@"legs"], @"6");
    CHECK([[a valueForKey:@"place"] rectValue].origin.y == 2);
    NSURL *u = [NSURL URLWithString:@"https://example.org:8080/a%20b/c.txt?x=1#top"];
    SAME(u.host, @"example.org");
    SAME(u.path, @"/a b/c.txt");
    SAME(u.port, @"8080");
    SAME(u.query, @"x=1");
    SAME([[NSURL fileURLWithPath:@"/tmp/ä b"] absoluteString], @"file:///tmp/%C3%A4%20b");
    SAME([NSDate dateWithTimeIntervalSince1970:86400], @"1970-01-02 00:00:00 +0000");
    NSError *e = [NSError errorWithDomain:@"D" code:4 userInfo:@{ NSLocalizedDescriptionKey : @"it broke" }];
    SAME(e.localizedDescription, @"it broke");
    e = nil;
    CHECK(![NSString stringWithContentsOfFile:@"/nowhere/at/all" encoding:NSUTF8StringEncoding error:&e] && e.code == 260);
}

@interface Clock : NSObject {
  @public
    int ticks;
    int late;
    int notes;
    BOOL aside;
}
@end
@implementation Clock
- (void)tick:(NSTimer *)t {
    if (++ticks == 3) [t invalidate];
}
- (void)late:(NSNumber *)by { late += by.intValue; }
- (void)note:(NSNotification *)n { notes += [n.userInfo[@"n"] intValue]; }
- (void)work:(id)what {
    aside = !NSThread.isMainThread;
    [self performSelectorOnMainThread:@selector(late:) withObject:what waitUntilDone:YES];
}
@end

static void turns(void) {
    Clock *c = [Clock new];
    NSTimer *t = [NSTimer scheduledTimerWithTimeInterval:0.01 target:c selector:@selector(tick:) userInfo:nil repeats:YES];
    __block int once = 0;
    [NSTimer scheduledTimerWithTimeInterval:0.005 repeats:NO block:^(NSTimer *x) {
        (void)x;
        ++once;
    }];
    [c performSelector:@selector(late:) withObject:@5 afterDelay:0.02];
    [NSThread detachNewThreadSelector:@selector(work:) toTarget:c withObject:@100];
    dispatch_async(dispatch_get_main_queue(), ^{ ++once; });
    dispatch_after(dispatch_time(0, 15000000), dispatch_get_main_queue(), ^{ ++once; });
    for (int i = 0; i < 100 && !(c->ticks == 3 && c->late == 105 && once == 3); ++i) [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    CHECK(c->ticks == 3 && !t.isValid && c->late == 105 && once == 3 && c->aside);
    NSNotificationCenter *n = [NSNotificationCenter defaultCenter];
    [n addObserver:c selector:@selector(note:) name:@"Ping" object:nil];
    __block int heard = 0;
    id token = [n addObserverForName:@"Ping" object:c queue:nil usingBlock:^(NSNotification *x) { heard += x.object == c; }];
    [n postNotificationName:@"Ping" object:nil userInfo:@{ @"n" : @3 }];
    [n postNotificationName:@"Ping" object:c userInfo:@{ @"n" : @4 }];
    [n postNotificationName:@"Pong" object:c];
    [n removeObserver:c];
    [n removeObserver:token];
    [n postNotificationName:@"Ping" object:c userInfo:@{ @"n" : @9 }];
    CHECK(c->notes == 7 && heard == 1);
}

static void queues(void) {
    dispatch_queue_t any = dispatch_get_global_queue(0, 0), line = dispatch_queue_create("line", NULL);
    __block int sum = 0;
    __block int wrong = 0;
    dispatch_group_t g = dispatch_group_create();
    for (int i = 1; i <= 200; ++i)
        dispatch_group_async(g, any, ^{
            dispatch_sync(line, ^{
                static int inside;
                if (inside++) ++wrong;
                sum += i;
                --inside;
            });
        });
    CHECK(dispatch_group_wait(g, ~0UL) == 0 && sum == 20100 && !wrong);
    NSMutableArray *order = [NSMutableArray array];
    for (int i = 0; i < 20; ++i) dispatch_async(line, ^{ [order addObject:@(i)]; });
    __block NSUInteger seen = 0;
    dispatch_sync(line, ^{ seen = order.count; });
    CHECK(seen == 20 && [order[19] intValue] == 19);
    dispatch_semaphore_t s = dispatch_semaphore_create(0);
    dispatch_async(any, ^{ dispatch_semaphore_signal(s); });
    CHECK(dispatch_semaphore_wait(s, ~0UL) == 0 && dispatch_semaphore_wait(s, dispatch_time(0, 1000000)) != 0);
    static long flag;
    __block int once = 0;
    for (int i = 0; i < 3; ++i) dispatch_once(&flag, ^{ ++once; });
    CHECK(once == 1);
    NSOperationQueue *q = [[NSOperationQueue alloc] init];
    q.maxConcurrentOperationCount = 1;
    __block int done = 0;
    for (int i = 0; i < 30; ++i) [q addOperationWithBlock:^{ ++done; }];
    [q waitUntilAllOperationsAreFinished];
    CHECK(done == 30);
    @synchronized(q) {
        @synchronized(q) {
            CHECK(1);
        }
    }
}

static NSString *shout(id self, SEL name) { return [[self description] stringByAppendingFormat:@"! (%@)", NSStringFromSelector(name)]; }
static void making(void) {
    Class c = objc_allocateClassPair([NSObject class], "MadeHere", 0);
    class_addMethod(c, @selector(speak), (IMP)shout, "@@:");
    class_addMethod(c, @selector(description), imp_implementationWithBlock(^(id self) {
        (void)self;
        return @"made";
    }), "@@:");
    objc_registerClassPair(c);
    SAME([(id)[NSClassFromString(@"MadeHere") new] speak], @"made! (speak)");
    static char key;
    __weak id watched;
    @autoreleasepool {
        NSObject *o = [NSObject new], *tied = [NSObject new];
        watched = tied;
        objc_setAssociatedObject(o, &key, tied, 1);
        tied = nil;
        CHECK(objc_getAssociatedObject(o, &key) == watched && watched);
    }
    CHECK(watched == nil);
}

static NSString *made(NSString *place, NSString *name) { return [place stringByAppendingPathComponent:name]; }
static void files(void) {
    NSFileManager *m = NSFileManager.defaultManager;
    NSString *home = NSHomeDirectory();
    NSError *e = nil;
    NSString *deep = made(home, @"a/b/c");
    CHECK([m createDirectoryAtPath:deep withIntermediateDirectories:YES attributes:nil error:&e] && !e);
    CHECK(![m createDirectoryAtPath:deep withIntermediateDirectories:NO attributes:nil error:&e] && e.code == 516);
    BOOL folder = NO;
    CHECK([m fileExistsAtPath:deep isDirectory:&folder] && folder);
    NSString *one = made(deep, @"one.txt"), *two = made(home, @"two.txt");
    CHECK([@"some wörds" writeToFile:one atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    CHECK([m copyItemAtPath:one toPath:two error:nil] && ![m copyItemAtPath:one toPath:two error:nil]);
    SAME([NSString stringWithContentsOfFile:two encoding:NSUTF8StringEncoding error:nil], @"some wörds");
    SAME([m attributesOfItemAtPath:two error:nil][NSFileSize], @"11");
    CHECK([[m attributesOfItemAtPath:deep error:nil][NSFileType] isEqual:NSFileTypeDirectory]);
    CHECK([m moveItemAtPath:two toPath:made(home, @"three.txt") error:nil] && ![m fileExistsAtPath:two]);
    SAME([[[m subpathsAtPath:home] sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@" "], @"a a/b a/b/c a/b/c/one.txt three.txt");
    CHECK([m removeItemAtPath:made(home, @"a") error:nil] && [m contentsOfDirectoryAtPath:home error:nil].count == 1);
    CHECK(![m removeItemAtPath:made(home, @"a") error:&e] && e.code == 4);

    NSDictionary *d = @{ @"name" : @"<x> & y", @"n" : @-3, @"half" : @0.5, @"on" : @YES, @"list" : @[ @"a", @[], @{} ], @"raw" : [NSData dataWithBytes:"\0\1\2\377" length:4], @"when" : [NSDate dateWithTimeIntervalSince1970:1000000000] };
    NSString *list = made(home, @"d.plist");
    CHECK([d writeToFile:list atomically:YES]);
    NSDictionary *back = [NSDictionary dictionaryWithContentsOfFile:list];
    CHECK([back isEqual:d]);
    CHECK([NSArray arrayWithContentsOfFile:list] == nil);
    static const unsigned char packed[] = { 'b', 'p', 'l', 'i', 's', 't', '0', '0', 0xD2, 1, 2, 3, 4, 0x51, 'a', 0x51, 'b', 0x10, 7, 0xA2, 5, 5, 0x09, 8, 13, 15, 17, 19, 22, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 23 };
    NSData *p = [NSData dataWithBytes:packed length:sizeof(packed)];
    NSUInteger format = 0;
    CHECK([[NSPropertyListSerialization propertyListWithData:p options:0 format:&format error:nil] isEqual:@{ @"a" : @7, @"b" : @[ @YES, @YES ] }] && format == 200);
    for (NSUInteger n = 0; n < sizeof(packed); ++n) {
        (void)[NSPropertyListSerialization propertyListWithData:[NSData dataWithBytes:packed length:n] options:0 format:nil error:nil];
        for (int bit = 0; bit < 8; ++bit) {
            NSMutableData *bad = [NSMutableData new];
            unsigned char b[sizeof(packed)];
            memcpy(b, packed, sizeof(b));
            b[n] ^= 1 << bit;
            [bad appendBytes:b length:sizeof(b)];
            (void)[NSPropertyListSerialization propertyListWithData:bad options:0 format:nil error:nil];
        }
    }

    NSData *j = [@"{\"a\": [1, 2.5, true, null, \"x\\u00e9\\n\"], \"b\": {}}" dataUsingEncoding:NSUTF8StringEncoding];
    id o = [NSJSONSerialization JSONObjectWithData:j options:0 error:&e];
    CHECK(!e && [o isEqual:@{ @"a" : @[ @1, @2.5, @YES, [NSNull null], @"x\u00e9\n" ], @"b" : @{} }]);
    SAME([[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:o options:2 error:nil] encoding:NSUTF8StringEncoding], @"{\"a\":[1,2.5,true,null,\"x\u00e9\\n\"],\"b\":{}}");
    for (NSString *bad in @[ @"", @"[1,]", @"{\"a\"}", @"[1] 2", @"\"open", @"tru", @"[-]" ]) CHECK(![NSJSONSerialization JSONObjectWithData:[bad dataUsingEncoding:NSUTF8StringEncoding] options:0 error:&e] && e.code == 3840);

    NSUserDefaults *u = NSUserDefaults.standardUserDefaults;
    [u registerDefaults:@{ @"size" : @12, @"name" : @"first" }];
    CHECK([u integerForKey:@"size"] == 12 && ![u boolForKey:@"none"]);
    [u setInteger:14 forKey:@"size"];
    [u setBool:YES forKey:@"on"];
    [u setObject:@[ @"x" ] forKey:@"list"];
    CHECK([u synchronize] && [u integerForKey:@"size"] == 14 && [u boolForKey:@"on"]);
    NSString *kept = made(home, [NSString stringWithFormat:@"Library/Preferences/%@.plist", NSProcessInfo.processInfo.processName]);
    CHECK([[NSDictionary dictionaryWithContentsOfFile:kept] isEqual:@{ @"size" : @14, @"on" : @YES, @"list" : @[ @"x" ] }]);
    [u removeObjectForKey:@"size"];
    CHECK([u integerForKey:@"size"] == 12);
    SAME([u stringForKey:@"name"], @"first");
    SAME([NSSearchPathForDirectoriesInDomains(9, 1, YES)[0] lastPathComponent], @"Documents");
    CHECK([NSBundle.mainBundle.executablePath hasPrefix:NSBundle.mainBundle.bundlePath] && NSProcessInfo.processInfo.arguments.count >= 1);
}

static void forms(void) {
    NSDate *d = [NSDate dateWithTimeIntervalSince1970:1000000000];
    NSDateFormatter *f = [NSDateFormatter new];
    f.dateFormat = @"yyyy-MM-dd 'at' HH:mm:ss";
    SAME([f stringFromDate:d], @"2001-09-09 at 01:46:40");
    CHECK([[f dateFromString:@"2001-09-09 at 01:46:40"] isEqual:d] && ![f dateFromString:@"2001-13-09 at 01:46:40"] && ![f dateFromString:@"soon"]);
    f.dateFormat = @"EEEE, d MMM yy, h:mm a";
    SAME([f stringFromDate:d], @"Sunday, 9 Sep 01, 1:46 AM");
    f = [NSDateFormatter new];
    f.dateStyle = 2;
    f.timeStyle = 1;
    SAME([f stringFromDate:d], @"Sep 9, 2001, 1:46 AM");

    NSCalendar *c = NSCalendar.currentCalendar;
    NSDateComponents *p = [c components:NSCalendarUnitYear | NSCalendarUnitMonth | NSCalendarUnitDay | NSCalendarUnitWeekday fromDate:d];
    CHECK(p.year == 2001 && p.month == 9 && p.day == 9 && p.weekday == 1 && p.hour == NSNotFound);
    p = [NSDateComponents new];
    p.year = 2024;
    p.month = 1;
    p.day = 31;
    NSDate *january = [c dateFromComponents:p], *february = [c dateByAddingUnit:NSCalendarUnitMonth value:1 toDate:january options:0];
    SAME(february, @"2024-02-29 00:00:00 +0000");
    CHECK([c components:NSCalendarUnitDay fromDate:january toDate:february options:0].day == 29);
    p = [c components:NSCalendarUnitMonth | NSCalendarUnitDay fromDate:february toDate:january options:0];
    CHECK(p.month == 0 && p.day == -29);

    NSNumberFormatter *n = [NSNumberFormatter new];
    n.numberStyle = 1;
    SAME([n stringFromNumber:@1234567.891], @"1,234,567.891");
    SAME([n stringFromNumber:@-1000], @"-1,000");
    n.maximumFractionDigits = 1;
    SAME([n stringFromNumber:@0.25], @"0.2");
    CHECK([[n numberFromString:@"1,234.5"] doubleValue] == 1234.5 && ![n numberFromString:@"x"]);
    n = [NSNumberFormatter new];
    n.numberStyle = 2;
    SAME([n stringFromNumber:@1999.5], @"$1,999.50");
    n = [NSNumberFormatter new];
    n.numberStyle = 3;
    SAME([n stringFromNumber:@0.42], @"42%");

    NSScanner *s = [NSScanner scannerWithString:@"  width: 12.5, count 7 end"];
    NSString *word = nil;
    double w = 0;
    NSInteger count = 0;
    CHECK([s scanUpToString:@":" intoString:&word] && [word isEqualToString:@"width"] && [s scanString:@":" intoString:nil] && [s scanDouble:&w] && w == 12.5);
    CHECK([s scanString:@", count" intoString:nil] && ![s scanString:@"8" intoString:nil] && [s scanInteger:&count] && count == 7 && !s.atEnd);
    CHECK([s scanUpToString:@"!" intoString:&word] && [word isEqualToString:@"end"] && s.atEnd);

    SAME(NSStringFromRect(NSMakeRect(1, 2.5, 3, 4)), @"{{1, 2.5}, {3, 4}}");
    CHECK(NSRectFromString(@"{{1, 2.5}, {3, 4}}").origin.y == 2.5);
    NSRect a = NSMakeRect(0, 0, 10, 10), b = NSMakeRect(5, 5, 10, 10), x, y;
    CHECK(NSIntersectionRect(a, b).size.width == 5 && NSUnionRect(a, b).size.height == 15 && NSInsetRect(a, 2, 3).size.height == 4 && NSZeroRect.size.width == 0);
    NSDivideRect(a, &x, &y, 3, 3);
    CHECK(x.origin.y == 7 && x.size.height == 3 && y.size.height == 7 && NSPointInRect(NSMakePoint(0, 9), a) && !NSPointInRect(NSMakePoint(10, 9), a));
    CHECK(CGRectIsNull(CGRectIntersection(a, NSMakeRect(20, 20, 1, 1))) && CGRectIsNull(CGRectNull));
    CFStringRef plain = CFStringCreateWithCString(0, "h\303\251", 0x08000100);
    CHECK(CFStringGetLength(plain) == 2 && [(__bridge NSString *)plain isEqualToString:@"h\u00e9"]);
    CFRelease(plain);
    CHECK([(__bridge id)kCFBooleanTrue isEqual:@YES]);
}

static void marks(void) {
    NSMutableAttributedString *t = [[NSMutableAttributedString alloc] initWithString:@"red and blue"];
    [t addAttribute:@"colour" value:@"red" range:NSMakeRange(0, 3)];
    [t addAttribute:@"colour" value:@"blue" range:NSMakeRange(8, 4)];
    NSRange r;
    CHECK([[t attribute:@"colour" atIndex:1 effectiveRange:&r] isEqual:@"red"] && r.location == 0 && r.length == 3);
    CHECK(![t attribute:@"colour" atIndex:4 effectiveRange:&r] && r.location == 3 && r.length == 5);
    [t replaceCharactersInRange:NSMakeRange(0, 3) withString:@"crimson"];
    SAME(t.string, @"crimson and blue");
    CHECK([[t attribute:@"colour" atIndex:6 effectiveRange:&r] isEqual:@"red"] && r.length == 7);
    NSAttributedString *part = [t attributedSubstringFromRange:NSMakeRange(5, 8)];
    SAME(part, @"on and b");
    CHECK([[part attribute:@"colour" atIndex:7 effectiveRange:&r] isEqual:@"blue"] && r.length == 1);
    [t removeAttribute:@"colour" range:NSMakeRange(0, t.length)];
    CHECK([t attributesAtIndex:0 effectiveRange:&r].count == 0 && r.length == 16);
    [t appendAttributedString:[[NSAttributedString alloc] initWithString:@"!" attributes:@{ @"big" : @1 }]];
    CHECK([[t attribute:@"big" atIndex:16 effectiveRange:0] isEqual:@1] && t.length == 17);
    @try {
        [t replaceCharactersInRange:NSMakeRange(10, 8) withString:@""];
        CHECK(0);
    } @catch (NSException *x) { SAME(x.name, NSRangeException); }
}

@interface Paper : NSObject
@property(nonatomic) NSUndoManager *undo;
@property(nonatomic, copy) NSString *words;
@end
@implementation Paper
- (void)write:(NSString *)s {
    [[self.undo prepareWithInvocationTarget:self] write:self.words];
    self.words = s;
}
- (void)swap:(NSString *)s {
    [self.undo registerUndoWithTarget:self selector:@selector(swap:) object:self.words];
    self.words = s;
}
@end
static void undoing(void) {
    Paper *p = [Paper new];
    p.undo = [NSUndoManager new];
    p.words = @"0";
    for (NSString *s in @[ @"1", @"2" ]) {
        [p.undo beginUndoGrouping];
        [p write:s];
        [p.undo endUndoGrouping];
    }
    [p.undo beginUndoGrouping];
    [p swap:@"3"];
    [p swap:@"4"];
    [p.undo endUndoGrouping];
    [p.undo undo];
    SAME(p.words, @"2");
    [p.undo undo];
    [p.undo undo];
    SAME(p.words, @"0");
    CHECK(!p.undo.canUndo && p.undo.canRedo);
    [p.undo redo];
    [p.undo redo];
    [p.undo redo];
    SAME(p.words, @"4");
    CHECK(p.undo.canUndo && !p.undo.canRedo);
    [p.undo undo];
    [p.undo beginUndoGrouping];
    [p write:@"other"];
    [p.undo endUndoGrouping];
    CHECK(!p.undo.canRedo);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc > 1 && !strcmp(argv[1], "throw")) [NSException raise:@"Loud" format:@"nobody caught %@", @[ @1 ]];
        if (argc > 1 && !strcmp(argv[1], "log")) NSLog(@"%@ says %d", @"log", 7);
        messages();
        forwarding();
        exceptions();
        blocks();
        texts();
        lists();
        values();
        turns();
        queues();
        making();
        NSString *own = [NSString stringWithFormat:@"%@/objects.%d", NSTemporaryDirectory(), getpid()];
        if (mkdir(own.UTF8String, 0700) == 0) {
            setenv("HOME", own.UTF8String, 1);
            files();
            forms();
            marks();
            undoing();
            CHECK([NSFileManager.defaultManager removeItemAtPath:own error:nil]);
        } else CHECK(!"a folder of its own");
    }
    printf("objects: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
