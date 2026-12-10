<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Parity: Foundation

Generation: 27.x index snapshot 2026-12-10

Demand counts nodes of Apple's public documentation index by type. Supply counts the `@interface` and `@protocol` declarations in our headers under `Frameworks/<framework>/include` and `upstream`. Names and counts only.

## Demand

| type | count |
| --- | ---: |
| class | 637 |
| protocol | 142 |
| method | 8533 |
| property | 20590 |
| struct | 1122 |
| enum | 701 |
| typealias | 629 |
| article | 78 |
| associatedtype | 20 |
| case | 3552 |
| collection | 482 |
| func | 394 |
| groupMarker | 9279 |
| init | 2078 |
| macro | 258 |
| module | 2 |
| op | 126 |
| sampleCode | 15 |
| subscript | 142 |
| symbol | 108 |
| var | 2606 |
| total | 51494 |

## Supply

| declaration | count |
| --- | ---: |
| class | 331 |
| protocol | 12 |
| total | 343 |

## Gap

| kind | demand | supply | gap |
| --- | ---: | ---: | ---: |
| class | 637 | 331 | 306 |
| protocol | 142 | 12 | 130 |

## Supplied names

class: CFSSLHandler CFUID NSAffineTransform NSArchiver NSArray NSArray_concrete NSArray_placeholder NSAssertionHandler NSAttributedString NSAttributedString_manyAttributes NSAttributedString_nilAttributes NSAttributedString_oneAttribute NSAttributedString_placeholder NSAutoreleasePool NSBundle NSCFString NSCachedURLResponse NSCalendar NSCalendarDate NSCancelInputSource_posix NSCancelInputSource_win32 NSCharacterSet NSCharacterSet_bitmap NSCharacterSet_range NSCharacterSet_rangeInverted NSCharacterSet_string NSClassDescription NSCoder NSComparisonPredicate NSCompoundPredicate NSConcreteDirectoryEnumerator NSCondition NSConditionLock NSConditionLock_posix NSConditionLock_win32 NSCondition_posix NSCondition_win32 NSConnection NSConstantString NSConstantString_tiny NSCountedSet NSDarwinString NSData NSData_concrete NSData_mapped NSDate NSDateComponents NSDateFormatter NSDate_timeInterval NSDecimalNumber NSDecimalNumberPlaceholder NSDelayedPerform NSDictionary NSDictionary_CF NSDictionary_mapTable NSDirectoryEnumerator NSDistantObject NSDistributedLock NSDistributedNotificationCenter NSEnumerator NSEnumerator_array NSEnumerator_arrayReverse NSEnumerator_dictionaryKeys NSEnumerator_dictionaryObjects NSEnumerator_set NSError NSException NSExpression NSExpression_array NSExpression_assignment NSExpression_constant NSExpression_function NSExpression_keypath NSExpression_operator NSExpression_self NSExpression_variable NSFileHandle NSFileHandle_posix NSFileHandle_stream NSFileHandle_win32 NSFileManager NSFileManager_posix NSFileManager_win32 NSFormatter NSHTTPCookie NSHTTPCookieStorage NSHTTPURLResponse NSHandleMonitorSet_win32 NSHandleMonitor_win32 NSHost NSIndexPath NSIndexSet NSInputSource NSInputSourceSet NSInputStream NSInputStream_data NSInputStream_file NSInputStream_socket NSInvocation NSInvocationOperation NSKVCMutableArray NSKVOInfoPerObject NSKeyObserver NSKeyPathObserver NSKeyedArchiver NSKeyedUnarchiver NSLocale NSLock NSLock_posix NSLock_win32 NSMapTable NSMessagePort NSMessagePortNameServer NSMethodSignature NSMutableArray NSMutableArray_concrete NSMutableAttributedString NSMutableAttributedString_concrete NSMutableCharacterSet NSMutableCharacterSet_bitmap NSMutableData NSMutableData_concrete NSMutableDictionary NSMutableDictionary_CF NSMutableIndexSet NSMutableSet NSMutableSet_concrete NSMutableString NSMutableString_proxyToMutableAttributedString NSMutableString_unicodePtr NSMutableURLRequest NSNetService NSNetServiceBrowser NSNotification NSNotificationAndModes NSNotificationCenter NSNotificationObserver NSNotificationQueue NSNotification_concrete NSNull NSNumber NSNumberFormatter NSNumber_BOOL NSNumber_CF NSNumber_char NSNumber_double NSNumber_double_const NSNumber_float NSNumber_int NSNumber_long NSNumber_longLong NSNumber_placeholder NSNumber_short NSNumber_unsignedChar NSNumber_unsignedInt NSNumber_unsignedLong NSNumber_unsignedLongLong NSNumber_unsignedShort NSObject NSObjectToObservers NSOldXMLAttribute NSOldXMLDocument NSOldXMLElement NSOldXMLReader NSOperation NSOperationQueue NSOrderedPerform NSOrthography NSOutputStream NSOutputStream_buffer NSOutputStream_data NSOutputStream_file NSOutputStream_socket NSParentDeathMonitor_win32 NSPersistantDomain NSPersistantDomain_posix NSPersistantDomain_win32 NSPipe NSPipe_posix NSPipe_win32 NSPlatform NSPlatform_bsd NSPlatform_darwin NSPlatform_linux NSPlatform_posix NSPlatform_ravynOS NSPlatform_solaris NSPlatform_win32 NSPort NSPortCoder NSPortMessage NSPortNameServer NSPredicate NSPredicate_BOOL NSProcessInfo NSPropertyListReader NSPropertyListReader_binary1 NSPropertyListReader_vintage NSPropertyListReader_xml1 NSPropertyListSerialization NSPropertyListWriter_vintage NSPropertyListWriter_xml1 NSProtocolChecker NSProxy NSReadInBackground_win32 NSRecursiveLock NSRecursiveLock_posix NSRecursiveLock_win32 NSRunLoop NSRunLoopState NSRunLoopState_posix NSRunLoopState_windows NSScanner NSScanner_concrete NSSelectInputSource NSSelectInputSourceSet NSSelectSet NSSelectSet_bsd NSSelectSet_windows NSSet NSSet_concrete NSSet_placeholder NSSocket NSSocketPort NSSocketPortNameServer NSSocketPort_posix NSSocket_windows NSSortDescriptor NSSpellEngine NSSpellServer NSStream NSString NSString_isoLatin1 NSString_isoLatin2 NSString_macOSRoman NSString_nextstep NSString_nextstepCString NSString_placeholder NSString_unicode NSString_unicodePtr NSString_win1252 NSTask NSTask_posix NSTask_win32 NSTextCheckingResult NSThread NSTimeZone NSTimeZoneTransition NSTimeZoneType NSTimeZone_absolute NSTimeZone_posix NSTimeZone_win32 NSTimer NSTimer_concrete NSTimer_invocation NSTimer_targetAction NSURL NSURLAuthenticationChallenge NSURLCache NSURLConnection NSURLConnectionState NSURLCredential NSURLCredentialStorage NSURLDownload NSURLHandle NSURLProtectionSpace NSURLProtocol NSURLProtocol_http NSURLRequest NSURLResponse NSUnarchiver NSUndoGroup NSUndoManager NSUserDefaults NSValue NSValueTransformer NSValueTransformer_IsNil NSValueTransformer_IsNotNil NSValueTransformer_KeyedUnarchiveFromData NSValueTransformer_NegateBoolean NSValueTransformer_UnarchiveFromData NSValue_concrete NSValue_nonRetainedObject NSValue_placeholder NSValue_pointer NSXMLDTD NSXMLDTDNode NSXMLDocument NSXMLElement NSXMLNode NSXMLParser NSZombieObject __builtin_NSString for
protocol: NSCoding NSCopying NSDecimalNumberBehaviors NSFastEnumeration NSKeyValueObserver NSLocking NSMutableCopying NSNetServiceDelegate NSSpellServerDelegate NSURLAuthenticationChallengeSender NSURLProtocolClient NSXMLParserDelegate
