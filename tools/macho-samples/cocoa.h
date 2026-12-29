#pragma once
#include "mac.h"

typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((void *)0)
typedef long NSInteger;
typedef unsigned long NSUInteger;
typedef unsigned short unichar;
typedef double CGFloat;
typedef double NSTimeInterval;
typedef struct objc_selector *SEL;
typedef struct objc_class *Class;
typedef struct objc_method *Method;
typedef id (*IMP)(id, SEL, ...);
typedef struct CGPoint { CGFloat x, y; } CGPoint;
typedef struct CGSize { CGFloat width, height; } CGSize;
typedef struct CGRect { CGPoint origin; CGSize size; } CGRect;
typedef struct _NSRange { NSUInteger location, length; } NSRange;
typedef CGPoint NSPoint;
typedef CGSize NSSize;
typedef CGRect NSRect;
typedef struct _NSZone NSZone;
enum { NSNotFound = 0x7FFFFFFFFFFFFFFFL };
typedef NSInteger NSComparisonResult;
enum { NSOrderedAscending = -1, NSOrderedSame, NSOrderedDescending };
typedef NSComparisonResult (^NSComparator)(id a, id b);
static inline NSRange NSMakeRange(NSUInteger at, NSUInteger n) { return (NSRange){ at, n }; }
static inline NSPoint NSMakePoint(CGFloat x, CGFloat y) { return (NSPoint){ x, y }; }
static inline NSSize NSMakeSize(CGFloat w, CGFloat h) { return (NSSize){ w, h }; }
static inline NSRect NSMakeRect(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { return (NSRect){ { x, y }, { w, h } }; }

@class NSString, NSArray, NSMutableArray, NSDictionary, NSMutableDictionary, NSSet, NSData, NSDate, NSError, NSMethodSignature, NSInvocation, NSCharacterSet, NSIndexSet, NSEnumerator, NSNumber, NSURL, NSNotification, NSOperationQueue, NSThread;
@protocol NSObject
@end
@protocol NSCopying
- (id)copyWithZone:(NSZone *)zone;
@end
typedef struct { unsigned long state; __unsafe_unretained id *itemsPtr; unsigned long *mutationsPtr; unsigned long extra[5]; } NSFastEnumerationState;
@protocol NSFastEnumeration
- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)state objects:(__unsafe_unretained id[])items count:(NSUInteger)n;
@end

__attribute__((objc_root_class)) @interface NSObject <NSObject> { Class isa; }
+ (void)load;
+ (void)initialize;
+ (instancetype)alloc;
+ (instancetype)new;
+ (Class)class;
+ (Class)superclass;
+ (BOOL)resolveInstanceMethod:(SEL)name;
+ (BOOL)instancesRespondToSelector:(SEL)name;
- (instancetype)init;
- (void)dealloc;
- (id)copy;
- (id)mutableCopy;
- (Class)class;
- (instancetype)self;
- (NSString *)description;
- (NSUInteger)hash;
- (BOOL)isEqual:(id)other;
- (BOOL)isKindOfClass:(Class)c;
- (BOOL)isMemberOfClass:(Class)c;
- (BOOL)respondsToSelector:(SEL)name;
- (BOOL)conformsToProtocol:(Protocol *)p;
- (id)performSelector:(SEL)name;
- (id)performSelector:(SEL)name withObject:(id)a;
- (void)performSelector:(SEL)name withObject:(id)a afterDelay:(NSTimeInterval)seconds;
- (void)performSelectorOnMainThread:(SEL)name withObject:(id)a waitUntilDone:(BOOL)wait;
- (id)forwardingTargetForSelector:(SEL)name;
- (NSMethodSignature *)methodSignatureForSelector:(SEL)name;
- (void)forwardInvocation:(NSInvocation *)call;
- (id)valueForKey:(NSString *)key;
- (id)valueForKeyPath:(NSString *)path;
- (void)setValue:(id)value forKey:(NSString *)key;
- (void)setValue:(id)value forKeyPath:(NSString *)path;
@end

@interface NSString : NSObject <NSCopying>
@property(readonly) NSUInteger length;
@property(readonly) const char *UTF8String;
@property(readonly) int intValue;
@property(readonly) NSInteger integerValue;
@property(readonly) double doubleValue;
@property(readonly) BOOL boolValue;
@property(readonly) NSString *uppercaseString, *lowercaseString, *capitalizedString, *lastPathComponent, *pathExtension, *stringByDeletingLastPathComponent, *stringByDeletingPathExtension;
@property(readonly) NSArray *pathComponents;
+ (instancetype)string;
+ (instancetype)stringWithFormat:(NSString *)f, ...;
+ (instancetype)stringWithUTF8String:(const char *)s;
+ (instancetype)stringWithContentsOfFile:(NSString *)path encoding:(NSUInteger)how error:(NSError **)error;
- (instancetype)initWithFormat:(NSString *)f, ...;
- (instancetype)initWithUTF8String:(const char *)s;
- (instancetype)initWithData:(NSData *)d encoding:(NSUInteger)how;
- (unichar)characterAtIndex:(NSUInteger)i;
- (BOOL)isEqualToString:(NSString *)s;
- (NSComparisonResult)compare:(NSString *)s;
- (NSComparisonResult)compare:(NSString *)s options:(NSUInteger)how;
- (NSComparisonResult)caseInsensitiveCompare:(NSString *)s;
- (BOOL)hasPrefix:(NSString *)s;
- (BOOL)hasSuffix:(NSString *)s;
- (BOOL)containsString:(NSString *)s;
- (NSRange)rangeOfString:(NSString *)s;
- (NSRange)rangeOfString:(NSString *)s options:(NSUInteger)how;
- (NSRange)rangeOfCharacterFromSet:(NSCharacterSet *)set;
- (NSString *)substringFromIndex:(NSUInteger)i;
- (NSString *)substringToIndex:(NSUInteger)i;
- (NSString *)substringWithRange:(NSRange)r;
- (NSString *)stringByAppendingString:(NSString *)s;
- (NSString *)stringByAppendingFormat:(NSString *)f, ...;
- (NSString *)stringByAppendingPathComponent:(NSString *)s;
- (NSString *)stringByReplacingOccurrencesOfString:(NSString *)a withString:(NSString *)b;
- (NSString *)stringByTrimmingCharactersInSet:(NSCharacterSet *)set;
- (NSArray *)componentsSeparatedByString:(NSString *)s;
- (NSData *)dataUsingEncoding:(NSUInteger)how;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)safely encoding:(NSUInteger)how error:(NSError **)error;
@end
@interface NSMutableString : NSString
+ (instancetype)stringWithCapacity:(NSUInteger)n;
- (void)appendString:(NSString *)s;
- (void)appendFormat:(NSString *)f, ...;
- (void)insertString:(NSString *)s atIndex:(NSUInteger)i;
- (void)deleteCharactersInRange:(NSRange)r;
- (void)setString:(NSString *)s;
- (void)replaceCharactersInRange:(NSRange)r withString:(NSString *)s;
- (NSUInteger)replaceOccurrencesOfString:(NSString *)a withString:(NSString *)b options:(NSUInteger)how range:(NSRange)r;
@end
enum { NSASCIIStringEncoding = 1, NSUTF8StringEncoding = 4, NSISOLatin1StringEncoding = 5, NSUTF16LittleEndianStringEncoding = 0x94000100 };
enum { NSCaseInsensitiveSearch = 1, NSLiteralSearch = 2, NSBackwardsSearch = 4, NSAnchoredSearch = 8, NSNumericSearch = 64 };
@interface NSCharacterSet : NSObject
@property(class, readonly) NSCharacterSet *whitespaceCharacterSet, *whitespaceAndNewlineCharacterSet, *decimalDigitCharacterSet, *letterCharacterSet;
@property(readonly) NSCharacterSet *invertedSet;
+ (instancetype)characterSetWithCharactersInString:(NSString *)s;
- (BOOL)characterIsMember:(unichar)c;
@end

@interface NSValue : NSObject
+ (NSValue *)valueWithRect:(NSRect)r;
+ (NSValue *)valueWithPoint:(NSPoint)p;
+ (NSValue *)valueWithRange:(NSRange)r;
- (NSRect)rectValue;
- (NSPoint)pointValue;
- (NSRange)rangeValue;
@end
@interface NSNumber : NSValue
+ (NSNumber *)numberWithInt:(int)v;
+ (NSNumber *)numberWithUnsignedInt:(unsigned)v;
+ (NSNumber *)numberWithLong:(long)v;
+ (NSNumber *)numberWithUnsignedLong:(unsigned long)v;
+ (NSNumber *)numberWithLongLong:(long long)v;
+ (NSNumber *)numberWithUnsignedLongLong:(unsigned long long)v;
+ (NSNumber *)numberWithInteger:(NSInteger)v;
+ (NSNumber *)numberWithUnsignedInteger:(NSUInteger)v;
+ (NSNumber *)numberWithDouble:(double)v;
+ (NSNumber *)numberWithFloat:(float)v;
+ (NSNumber *)numberWithBool:(BOOL)v;
+ (NSNumber *)numberWithChar:(char)v;
@property(readonly) int intValue;
@property(readonly) NSInteger integerValue;
@property(readonly) NSUInteger unsignedIntegerValue;
@property(readonly) double doubleValue;
@property(readonly) BOOL boolValue;
@property(readonly) NSString *stringValue;
- (NSComparisonResult)compare:(NSNumber *)n;
@end
@interface NSNull : NSObject
+ (NSNull *)null;
@end

@interface NSArray<T> : NSObject <NSCopying, NSFastEnumeration>
@property(readonly) NSUInteger count;
@property(readonly) T firstObject, lastObject;
+ (instancetype)array;
+ (instancetype)arrayWithObject:(T)o;
+ (instancetype)arrayWithObjects:(T)o, ...;
+ (instancetype)arrayWithObjects:(const id[])o count:(NSUInteger)n;
+ (instancetype)arrayWithArray:(NSArray *)a;
- (T)objectAtIndex:(NSUInteger)i;
- (T)objectAtIndexedSubscript:(NSUInteger)i;
- (BOOL)containsObject:(id)o;
- (NSUInteger)indexOfObject:(id)o;
- (NSArray *)subarrayWithRange:(NSRange)r;
- (NSArray *)arrayByAddingObject:(id)o;
- (NSString *)componentsJoinedByString:(NSString *)s;
- (NSArray *)sortedArrayUsingSelector:(SEL)s;
- (NSArray *)sortedArrayUsingComparator:(NSComparator)c;
- (NSArray *)sortedArrayUsingDescriptors:(NSArray *)d;
- (NSEnumerator *)objectEnumerator;
- (NSEnumerator *)reverseObjectEnumerator;
- (void)enumerateObjectsUsingBlock:(void (^)(T o, NSUInteger i, BOOL *stop))block;
- (void)makeObjectsPerformSelector:(SEL)s;
+ (instancetype)arrayWithContentsOfFile:(NSString *)path;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)safely;
@end
@interface NSMutableArray<T> : NSArray <T>
+ (instancetype)arrayWithCapacity:(NSUInteger)n;
- (void)addObject:(T)o;
- (void)insertObject:(T)o atIndex:(NSUInteger)i;
- (void)removeObjectAtIndex:(NSUInteger)i;
- (void)removeObject:(T)o;
- (void)removeLastObject;
- (void)removeAllObjects;
- (void)replaceObjectAtIndex:(NSUInteger)i withObject:(T)o;
- (void)setObject:(T)o atIndexedSubscript:(NSUInteger)i;
- (void)exchangeObjectAtIndex:(NSUInteger)a withObjectAtIndex:(NSUInteger)b;
- (void)sortUsingSelector:(SEL)s;
- (void)sortUsingComparator:(NSComparator)c;
- (void)addObjectsFromArray:(NSArray *)a;
@end
@interface NSEnumerator : NSObject <NSFastEnumeration>
- (id)nextObject;
- (NSArray *)allObjects;
@end
@interface NSDictionary<K, V> : NSObject <NSCopying, NSFastEnumeration>
@property(readonly) NSUInteger count;
@property(readonly) NSArray *allKeys, *allValues;
+ (instancetype)dictionary;
+ (instancetype)dictionaryWithObjects:(const id[])o forKeys:(const id[])k count:(NSUInteger)n;
+ (instancetype)dictionaryWithContentsOfFile:(NSString *)path;
- (V)objectForKey:(K)k;
- (V)objectForKeyedSubscript:(K)k;
- (void)enumerateKeysAndObjectsUsingBlock:(void (^)(K k, V v, BOOL *stop))block;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)safely;
@end
@interface NSMutableDictionary<K, V> : NSDictionary <K, V>
- (void)setObject:(V)o forKey:(K)k;
- (void)setObject:(V)o forKeyedSubscript:(K)k;
- (void)removeObjectForKey:(K)k;
- (void)removeAllObjects;
@end
@interface NSSet : NSObject <NSCopying, NSFastEnumeration>
@property(readonly) NSUInteger count;
+ (instancetype)setWithObjects:(id)o, ...;
+ (instancetype)setWithArray:(NSArray *)a;
- (BOOL)containsObject:(id)o;
- (NSArray *)allObjects;
@end
@interface NSMutableSet : NSSet
- (void)addObject:(id)o;
- (void)removeObject:(id)o;
@end
@interface NSIndexSet : NSObject
@property(readonly) NSUInteger count, firstIndex, lastIndex;
+ (instancetype)indexSetWithIndex:(NSUInteger)i;
- (BOOL)containsIndex:(NSUInteger)i;
- (void)enumerateIndexesUsingBlock:(void (^)(NSUInteger i, BOOL *stop))block;
@end
@interface NSMutableIndexSet : NSIndexSet
- (void)addIndex:(NSUInteger)i;
- (void)addIndexesInRange:(NSRange)r;
- (void)removeIndex:(NSUInteger)i;
@end
@interface NSSortDescriptor : NSObject
+ (instancetype)sortDescriptorWithKey:(NSString *)key ascending:(BOOL)up;
@end

@interface NSData : NSObject <NSCopying>
@property(readonly) NSUInteger length;
@property(readonly) const void *bytes;
+ (instancetype)dataWithBytes:(const void *)b length:(NSUInteger)n;
+ (instancetype)dataWithContentsOfFile:(NSString *)path;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)safely;
@end
@interface NSMutableData : NSData
- (void)appendBytes:(const void *)b length:(NSUInteger)n;
@end
@interface NSDate : NSObject <NSCopying>
@property(readonly) NSTimeInterval timeIntervalSinceNow, timeIntervalSince1970, timeIntervalSinceReferenceDate;
+ (instancetype)date;
+ (instancetype)dateWithTimeIntervalSinceNow:(NSTimeInterval)s;
+ (instancetype)dateWithTimeIntervalSince1970:(NSTimeInterval)s;
@end
@interface NSException : NSObject
@property(readonly) NSString *name, *reason;
@property(readonly) NSDictionary *userInfo;
+ (NSException *)exceptionWithName:(NSString *)name reason:(NSString *)reason userInfo:(NSDictionary *)facts;
+ (void)raise:(NSString *)name format:(NSString *)f, ...;
- (void)raise;
@end
@interface NSError : NSObject
@property(readonly) NSString *domain, *localizedDescription;
@property(readonly) NSInteger code;
@property(readonly) NSDictionary *userInfo;
+ (instancetype)errorWithDomain:(NSString *)d code:(NSInteger)c userInfo:(NSDictionary *)facts;
@end
@interface NSURL : NSObject
@property(readonly) NSString *absoluteString, *scheme, *host, *path, *query, *lastPathComponent;
@property(readonly) NSNumber *port;
@property(readonly) BOOL isFileURL;
+ (instancetype)URLWithString:(NSString *)s;
+ (instancetype)fileURLWithPath:(NSString *)s;
- (NSURL *)URLByAppendingPathComponent:(NSString *)s;
@end
@interface NSMethodSignature : NSObject
@property(readonly) NSUInteger numberOfArguments;
+ (NSMethodSignature *)signatureWithObjCTypes:(const char *)t;
@end
@interface NSInvocation : NSObject
@property SEL selector;
@property(strong) id target;
+ (NSInvocation *)invocationWithMethodSignature:(NSMethodSignature *)s;
- (void)getArgument:(void *)to atIndex:(NSInteger)i;
- (void)setArgument:(void *)from atIndex:(NSInteger)i;
- (void)getReturnValue:(void *)to;
- (void)setReturnValue:(void *)from;
- (void)invoke;
- (void)invokeWithTarget:(id)o;
@end
@interface NSTimer : NSObject
@property(readonly) BOOL isValid;
@property(readonly) id userInfo;
+ (NSTimer *)scheduledTimerWithTimeInterval:(NSTimeInterval)s target:(id)o selector:(SEL)n userInfo:(id)f repeats:(BOOL)r;
+ (NSTimer *)scheduledTimerWithTimeInterval:(NSTimeInterval)s repeats:(BOOL)r block:(void (^)(NSTimer *t))block;
- (void)invalidate;
@end
@interface NSRunLoop : NSObject
+ (NSRunLoop *)currentRunLoop;
- (void)runUntilDate:(NSDate *)d;
- (void)addTimer:(NSTimer *)t forMode:(NSString *)mode;
@end
@interface NSThread : NSObject
@property(class, readonly) BOOL isMainThread;
+ (void)sleepForTimeInterval:(NSTimeInterval)s;
+ (void)detachNewThreadSelector:(SEL)n toTarget:(id)o withObject:(id)a;
@end
@interface NSLock : NSObject
- (void)lock;
- (void)unlock;
@end
@interface NSNotification : NSObject
@property(readonly) NSString *name;
@property(readonly) id object;
@property(readonly) NSDictionary *userInfo;
@end
@interface NSNotificationCenter : NSObject
+ (NSNotificationCenter *)defaultCenter;
- (void)addObserver:(id)o selector:(SEL)s name:(NSString *)n object:(id)f;
- (id)addObserverForName:(NSString *)n object:(id)f queue:(NSOperationQueue *)q usingBlock:(void (^)(NSNotification *n))block;
- (void)postNotificationName:(NSString *)n object:(id)f;
- (void)postNotificationName:(NSString *)n object:(id)f userInfo:(NSDictionary *)d;
- (void)removeObserver:(id)o;
@end
@interface NSOperationQueue : NSObject
@property(class, readonly) NSOperationQueue *mainQueue;
@property NSInteger maxConcurrentOperationCount;
- (void)addOperationWithBlock:(void (^)(void))block;
- (void)waitUntilAllOperationsAreFinished;
@end

void NSLog(NSString *f, ...);
Class NSClassFromString(NSString *s);
NSString *NSStringFromClass(Class c);
SEL NSSelectorFromString(NSString *s);
NSString *NSStringFromSelector(SEL s);
extern NSString *const NSFileSize, *const NSFileType, *const NSFileTypeDirectory;
extern NSString *const NSDefaultRunLoopMode, *const NSRunLoopCommonModes, *const NSLocalizedDescriptionKey, *const NSInvalidArgumentException, *const NSRangeException, *const NSGenericException;

@interface NSPropertyListSerialization : NSObject
+ (NSData *)dataWithPropertyList:(id)o format:(NSUInteger)f options:(NSUInteger)how error:(NSError **)e;
+ (id)propertyListWithData:(NSData *)d options:(NSUInteger)how format:(NSUInteger *)f error:(NSError **)e;
@end
@interface NSJSONSerialization : NSObject
+ (NSData *)dataWithJSONObject:(id)o options:(NSUInteger)how error:(NSError **)e;
+ (id)JSONObjectWithData:(NSData *)d options:(NSUInteger)how error:(NSError **)e;
@end
@interface NSUserDefaults : NSObject
@property(class, readonly) NSUserDefaults *standardUserDefaults;
- (id)objectForKey:(NSString *)k;
- (NSString *)stringForKey:(NSString *)k;
- (NSInteger)integerForKey:(NSString *)k;
- (double)doubleForKey:(NSString *)k;
- (BOOL)boolForKey:(NSString *)k;
- (void)setObject:(id)o forKey:(NSString *)k;
- (void)setInteger:(NSInteger)v forKey:(NSString *)k;
- (void)setDouble:(double)v forKey:(NSString *)k;
- (void)setBool:(BOOL)v forKey:(NSString *)k;
- (void)removeObjectForKey:(NSString *)k;
- (void)registerDefaults:(NSDictionary *)d;
- (BOOL)synchronize;
@end
@interface NSFileManager : NSObject
@property(class, readonly) NSFileManager *defaultManager;
@property(readonly) NSString *currentDirectoryPath;
- (BOOL)fileExistsAtPath:(NSString *)p;
- (BOOL)fileExistsAtPath:(NSString *)p isDirectory:(BOOL *)folder;
- (NSArray *)contentsOfDirectoryAtPath:(NSString *)p error:(NSError **)e;
- (NSArray *)subpathsAtPath:(NSString *)p;
- (BOOL)createDirectoryAtPath:(NSString *)p withIntermediateDirectories:(BOOL)all attributes:(NSDictionary *)d error:(NSError **)e;
- (BOOL)removeItemAtPath:(NSString *)p error:(NSError **)e;
- (BOOL)copyItemAtPath:(NSString *)a toPath:(NSString *)b error:(NSError **)e;
- (BOOL)moveItemAtPath:(NSString *)a toPath:(NSString *)b error:(NSError **)e;
- (NSDictionary *)attributesOfItemAtPath:(NSString *)p error:(NSError **)e;
@end
@interface NSBundle : NSObject
@property(class, readonly) NSBundle *mainBundle;
@property(readonly) NSString *bundlePath, *resourcePath, *executablePath, *bundleIdentifier;
@property(readonly) NSDictionary *infoDictionary;
- (NSString *)pathForResource:(NSString *)n ofType:(NSString *)t;
@end
@interface NSProcessInfo : NSObject
@property(class, readonly) NSProcessInfo *processInfo;
@property(readonly) NSArray *arguments;
@property(readonly) NSDictionary *environment;
@property(readonly) NSString *processName;
@end
@interface NSScanner : NSObject
@property(readonly, getter=isAtEnd) BOOL atEnd;
@property NSUInteger scanLocation;
+ (instancetype)scannerWithString:(NSString *)s;
- (BOOL)scanInteger:(NSInteger *)to;
- (BOOL)scanDouble:(double *)to;
- (BOOL)scanString:(NSString *)s intoString:(NSString **)to;
- (BOOL)scanUpToString:(NSString *)s intoString:(NSString **)to;
- (BOOL)scanCharactersFromSet:(NSCharacterSet *)s intoString:(NSString **)to;
@end
@interface NSUndoManager : NSObject
@property(readonly) BOOL canUndo, canRedo;
- (id)prepareWithInvocationTarget:(id)t;
- (void)registerUndoWithTarget:(id)t selector:(SEL)s object:(id)o;
- (void)registerUndoWithTarget:(id)t handler:(void (^)(id))b;
- (void)beginUndoGrouping;
- (void)endUndoGrouping;
- (void)undo;
- (void)redo;
@end
@interface NSDateFormatter : NSObject
@property(copy) NSString *dateFormat;
@property NSUInteger dateStyle, timeStyle;
- (NSString *)stringFromDate:(NSDate *)d;
- (NSDate *)dateFromString:(NSString *)s;
@end
@interface NSNumberFormatter : NSObject
@property NSUInteger numberStyle;
@property NSUInteger minimumFractionDigits, maximumFractionDigits;
- (NSString *)stringFromNumber:(NSNumber *)n;
- (NSNumber *)numberFromString:(NSString *)s;
@end
@interface NSDateComponents : NSObject
@property NSInteger year, month, day, hour, minute, second, weekday;
@end
enum { NSCalendarUnitYear = 4, NSCalendarUnitMonth = 8, NSCalendarUnitDay = 16, NSCalendarUnitHour = 32, NSCalendarUnitWeekday = 512 };
@interface NSCalendar : NSObject
@property(class, readonly) NSCalendar *currentCalendar;
- (NSDateComponents *)components:(NSUInteger)which fromDate:(NSDate *)d;
- (NSDateComponents *)components:(NSUInteger)which fromDate:(NSDate *)a toDate:(NSDate *)b options:(NSUInteger)how;
- (NSDate *)dateFromComponents:(NSDateComponents *)c;
- (NSDate *)dateByAddingUnit:(NSUInteger)u value:(NSInteger)n toDate:(NSDate *)d options:(NSUInteger)how;
@end
@interface NSAttributedString : NSObject <NSCopying>
@property(readonly) NSString *string;
@property(readonly) NSUInteger length;
- (instancetype)initWithString:(NSString *)s;
- (instancetype)initWithString:(NSString *)s attributes:(NSDictionary *)d;
- (NSDictionary *)attributesAtIndex:(NSUInteger)i effectiveRange:(NSRange *)r;
- (id)attribute:(NSString *)n atIndex:(NSUInteger)i effectiveRange:(NSRange *)r;
- (NSAttributedString *)attributedSubstringFromRange:(NSRange)r;
- (BOOL)isEqualToAttributedString:(NSAttributedString *)o;
@end
@interface NSMutableAttributedString : NSAttributedString
- (void)addAttribute:(NSString *)n value:(id)v range:(NSRange)r;
- (void)setAttributes:(NSDictionary *)d range:(NSRange)r;
- (void)removeAttribute:(NSString *)n range:(NSRange)r;
- (void)replaceCharactersInRange:(NSRange)r withString:(NSString *)s;
- (void)appendAttributedString:(NSAttributedString *)s;
@end

NSString *NSTemporaryDirectory(void);
NSString *NSHomeDirectory(void);
NSArray *NSSearchPathForDirectoriesInDomains(NSUInteger which, NSUInteger where, BOOL open);
NSString *NSStringFromRect(NSRect r);
NSRect NSRectFromString(NSString *s);
NSRect NSInsetRect(NSRect r, CGFloat x, CGFloat y);
NSRect NSUnionRect(NSRect a, NSRect b);
NSRect NSIntersectionRect(NSRect a, NSRect b);
void NSDivideRect(NSRect r, NSRect *a, NSRect *b, CGFloat n, NSUInteger edge);
BOOL NSPointInRect(NSPoint p, NSRect r);
static inline CGRect CGRectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) { return (CGRect){ { x, y }, { w, h } }; }
extern const NSRect NSZeroRect;
extern const CGRect CGRectNull;
_Bool CGRectIsNull(CGRect r);
CGRect CGRectIntersection(CGRect a, CGRect b);
typedef const void *CFTypeRef;
typedef const struct __CFString *CFStringRef;
CFTypeRef CFRetain(CFTypeRef o);
void CFRelease(CFTypeRef o);
CFStringRef CFStringCreateWithCString(const void *from, const char *s, unsigned how);
long CFStringGetLength(CFStringRef s);
extern const CFTypeRef kCFBooleanTrue;

typedef struct dispatch_queue_s *dispatch_queue_t;
typedef struct dispatch_group_s *dispatch_group_t;
typedef struct dispatch_semaphore_s *dispatch_semaphore_t;
typedef void (^dispatch_block_t)(void);
extern struct dispatch_queue_s _dispatch_main_q;
#define dispatch_get_main_queue() (&_dispatch_main_q)
dispatch_queue_t dispatch_get_global_queue(long which, unsigned long flags);
dispatch_queue_t dispatch_queue_create(const char *label, void *how);
void dispatch_async(dispatch_queue_t q, dispatch_block_t b);
void dispatch_sync(dispatch_queue_t q, dispatch_block_t b);
void dispatch_after(unsigned long when, dispatch_queue_t q, dispatch_block_t b);
void dispatch_once(long *flag, dispatch_block_t b);
void dispatch_release(void *o);
unsigned long dispatch_time(unsigned long from, long more);
dispatch_group_t dispatch_group_create(void);
void dispatch_group_async(dispatch_group_t g, dispatch_queue_t q, dispatch_block_t b);
long dispatch_group_wait(dispatch_group_t g, unsigned long until);
void dispatch_group_notify(dispatch_group_t g, dispatch_queue_t q, dispatch_block_t b);
dispatch_semaphore_t dispatch_semaphore_create(long value);
long dispatch_semaphore_wait(dispatch_semaphore_t s, unsigned long until);
long dispatch_semaphore_signal(dispatch_semaphore_t s);

Class objc_getClass(const char *name);
Class objc_allocateClassPair(Class above, const char *name, unsigned long extra);
void objc_registerClassPair(Class c);
BOOL class_addMethod(Class c, SEL name, IMP run, const char *types);
Method class_getInstanceMethod(Class c, SEL name);
void method_exchangeImplementations(Method a, Method b);
id objc_getAssociatedObject(id o, const void *key);
void objc_setAssociatedObject(id o, const void *key, id value, unsigned long how);
IMP imp_implementationWithBlock(id block);
