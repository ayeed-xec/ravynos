<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# CoreFoundation exports

Expected symbol list for `CoreFoundation.framework` from the allowed CF-Lite
tree `Frameworks/CoreFoundation` (`CF-1153.18`, APSL-2.0, ADR-161) built from
the 67 sources named in `Manifests/CoreFoundation/manifest.toml` with the
patches in `Manifests/CoreFoundation/patches/`. The list was recorded from the
built framework (`Versions/A/CoreFoundation`) with `llvm-nm -gUj`; Mach-O names
carry a leading underscore. Both targets export the same **1304**
symbols listed under Both targets; neither target has target-only exports.
`Tests/userland/CoreFoundation/run.sh` compares each built framework against
this list.

The install name is
`/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation`
(compatibility and current version 150.0.0). The binary links `libSystem.B.dylib`
and, through its reexport, `libcorecrypto.dylib`; it links nothing else.

The list includes the public `CF*` and `kCF*` names the 67 sources define and
the private `__CF*` names those same sources export; it is what this build
exports and is not a stability promise for code outside this tree.

## Exports

Both targets:
  `_CFAbsoluteTimeAddGregorianUnits`, `_CFAbsoluteTimeGetCurrent`
  `_CFAbsoluteTimeGetDayOfWeek`, `_CFAbsoluteTimeGetDayOfYear`
  `_CFAbsoluteTimeGetDifferenceAsGregorianUnits`
  `_CFAbsoluteTimeGetGregorianDate`, `_CFAbsoluteTimeGetWeekOfYear`
  `_CFAllocatorAllocate`, `_CFAllocatorCreate`, `_CFAllocatorDeallocate`
  `_CFAllocatorGetContext`, `_CFAllocatorGetDefault`
  `_CFAllocatorGetPreferredSizeForSize`, `_CFAllocatorGetTypeID`
  `_CFAllocatorReallocate`, `_CFAllocatorSetDefault`, `_CFArrayAppendArray`
  `_CFArrayAppendValue`, `_CFArrayApplyFunction`, `_CFArrayBSearchValues`
  `_CFArrayContainsValue`, `_CFArrayCreate`, `_CFArrayCreateCopy`
  `_CFArrayCreateMutable`, `_CFArrayCreateMutableCopy`
  `_CFArrayExchangeValuesAtIndices`, `_CFArrayGetCount`
  `_CFArrayGetCountOfValue`, `_CFArrayGetFirstIndexOfValue`
  `_CFArrayGetLastIndexOfValue`, `_CFArrayGetTypeID`
  `_CFArrayGetValueAtIndex`, `_CFArrayGetValues`, `_CFArrayInsertValueAtIndex`
  `_CFArrayRemoveAllValues`, `_CFArrayRemoveValueAtIndex`
  `_CFArrayReplaceValues`, `_CFArraySetValueAtIndex`, `_CFArraySortValues`
  `_CFAutorelease`, `_CFBagAddValue`, `_CFBagApplyFunction`
  `_CFBagContainsValue`, `_CFBagCreate`, `_CFBagCreateCopy`
  `_CFBagCreateMutable`, `_CFBagCreateMutableCopy`, `_CFBagGetCount`
  `_CFBagGetCountOfValue`, `_CFBagGetTypeID`, `_CFBagGetValue`
  `_CFBagGetValueIfPresent`, `_CFBagGetValues`, `_CFBagRemoveAllValues`
  `_CFBagRemoveValue`, `_CFBagReplaceValue`, `_CFBagSetValue`
  `_CFBinaryHeapAddValue`, `_CFBinaryHeapApplyFunction`
  `_CFBinaryHeapContainsValue`, `_CFBinaryHeapCreate`
  `_CFBinaryHeapCreateCopy`, `_CFBinaryHeapGetCount`
  `_CFBinaryHeapGetCountOfValue`, `_CFBinaryHeapGetMinimum`
  `_CFBinaryHeapGetMinimumIfPresent`, `_CFBinaryHeapGetTypeID`
  `_CFBinaryHeapGetValues`, `_CFBinaryHeapRemoveAllValues`
  `_CFBinaryHeapRemoveMinimumValue`, `_CFBitVectorContainsBit`
  `_CFBitVectorCreate`, `_CFBitVectorCreateCopy`, `_CFBitVectorCreateMutable`
  `_CFBitVectorCreateMutableCopy`, `_CFBitVectorFlipBitAtIndex`
  `_CFBitVectorFlipBits`, `_CFBitVectorGetBitAtIndex`, `_CFBitVectorGetBits`
  `_CFBitVectorGetCount`, `_CFBitVectorGetCountOfBit`
  `_CFBitVectorGetFirstIndexOfBit`, `_CFBitVectorGetLastIndexOfBit`
  `_CFBitVectorGetTypeID`, `_CFBitVectorSetAllBits`
  `_CFBitVectorSetBitAtIndex`, `_CFBitVectorSetBits`, `_CFBitVectorSetCount`
  `_CFBooleanGetTypeID`, `_CFBooleanGetValue`
  `_CFBundleCopyAuxiliaryExecutableURL`, `_CFBundleCopyBuiltInPlugInsURL`
  `_CFBundleCopyBundleURL`, `_CFBundleCopyExecutableArchitectures`
  `_CFBundleCopyExecutableArchitecturesForURL`, `_CFBundleCopyExecutableURL`
  `_CFBundleCopyInfoDictionaryForURL`
  `_CFBundleCopyInfoDictionaryInDirectory`, `_CFBundleCopyLocalizedString`
  `_CFBundleCopyLocalizedStringForLocalization`
  `_CFBundleCopyPrivateFrameworksURL`, `_CFBundleCopyResourceURL`
  `_CFBundleCopyResourceURLForLocalization`
  `_CFBundleCopyResourceURLInDirectory`, `_CFBundleCopyResourceURLsOfType`
  `_CFBundleCopyResourceURLsOfTypeForLocalization`
  `_CFBundleCopyResourceURLsOfTypeInDirectory`
  `_CFBundleCopyResourcesDirectoryURL`, `_CFBundleCopySharedFrameworksURL`
  `_CFBundleCopySharedSupportURL`, `_CFBundleCopySupportFilesDirectoryURL`
  `_CFBundleCreate`, `_CFBundleCreateBundlesFromDirectory`
  `_CFBundleGetAllBundles`, `_CFBundleGetBundleWithIdentifier`
  `_CFBundleGetDataPointerForName`, `_CFBundleGetDataPointersForNames`
  `_CFBundleGetDevelopmentRegion`, `_CFBundleGetExecutableType`
  `_CFBundleGetFunctionPointerForName`, `_CFBundleGetFunctionPointersForNames`
  `_CFBundleGetIdentifier`, `_CFBundleGetInfoDictionary`
  `_CFBundleGetLocalInfoDictionary`, `_CFBundleGetMainBundle`
  `_CFBundleGetPackageInfo`, `_CFBundleGetPackageInfoInDirectory`
  `_CFBundleGetPlugIn`, `_CFBundleGetTypeID`
  `_CFBundleGetValueForInfoDictionaryKey`, `_CFBundleGetVersionNumber`
  `_CFBundleIsExecutableLoaded`, `_CFBundleLoadExecutable`
  `_CFBundleLoadExecutableAndReturnError`, `_CFBundlePreflightExecutable`
  `_CFBundleUnloadExecutable`, `_CFBurstTrieAdd`, `_CFBurstTrieAddCharacters`
  `_CFBurstTrieAddCharactersWithWeight`, `_CFBurstTrieAddUTF8String`
  `_CFBurstTrieAddUTF8StringWithWeight`, `_CFBurstTrieAddWithWeight`
  `_CFBurstTrieContains`, `_CFBurstTrieContainsCharacters`
  `_CFBurstTrieContainsUTF8String`, `_CFBurstTrieCreate`
  `_CFBurstTrieCreateCursorForBytes`, `_CFBurstTrieCreateFromFile`
  `_CFBurstTrieCreateFromMapBytes`, `_CFBurstTrieCreateWithOptions`
  `_CFBurstTrieCursorAdvanceForBytes`, `_CFBurstTrieCursorCreateByCopy`
  `_CFBurstTrieCursorGetPayload`, `_CFBurstTrieCursorIsEqual`
  `_CFBurstTrieCursorRelease`, `_CFBurstTrieFind`
  `_CFBurstTrieFindCharacters`, `_CFBurstTrieFindUTF8String`
  `_CFBurstTrieGetCount`, `_CFBurstTrieInsert`, `_CFBurstTrieInsertCharacters`
  `_CFBurstTrieInsertCharactersWithWeight`, `_CFBurstTrieInsertUTF8String`
  `_CFBurstTrieInsertUTF8StringWithWeight`, `_CFBurstTrieInsertWithWeight`
  `_CFBurstTriePrint`, `_CFBurstTrieRelease`, `_CFBurstTrieRetain`
  `_CFBurstTrieSerialize`, `_CFBurstTrieSerializeWithFileDescriptor`
  `_CFBurstTrieSetCursorForBytes`, `_CFBurstTrieTraverse`
  `_CFBurstTrieTraverseFromCursor`, `_CFBurstTrieTraverseWithCursor`
  `_CFCharacterSetAddCharactersInRange`
  `_CFCharacterSetAddCharactersInString`, `_CFCharacterSetCompact`
  `_CFCharacterSetCreateBitmapRepresentation`, `_CFCharacterSetCreateCopy`
  `_CFCharacterSetCreateInvertedSet`, `_CFCharacterSetCreateMutable`
  `_CFCharacterSetCreateMutableCopy`
  `_CFCharacterSetCreateWithBitmapRepresentation`
  `_CFCharacterSetCreateWithCharactersInRange`
  `_CFCharacterSetCreateWithCharactersInString`, `_CFCharacterSetFast`
  `_CFCharacterSetGetPredefined`, `_CFCharacterSetGetTypeID`
  `_CFCharacterSetHasMemberInPlane`, `_CFCharacterSetInitInlineBuffer`
  `_CFCharacterSetIntersect`, `_CFCharacterSetInvert`
  `_CFCharacterSetIsCharacterMember`, `_CFCharacterSetIsLongCharacterMember`
  `_CFCharacterSetIsSupersetOfSet`, `_CFCharacterSetIsSurrogatePairMember`
  `_CFCharacterSetRemoveCharactersInRange`
  `_CFCharacterSetRemoveCharactersInString`, `_CFCharacterSetUnion`
  `_CFCollection_non_gc_storage_error`, `_CFCopyDescription`
  `_CFCopyHomeDirectoryURL`, `_CFCopyHomeDirectoryURLForUser`
  `_CFCopySystemVersionString`, `_CFCopyTypeIDDescription`, `_CFCopyUserName`
  `_CFDataAppendBytes`, `_CFDataCreate`, `_CFDataCreateCopy`
  `_CFDataCreateMutable`, `_CFDataCreateMutableCopy`
  `_CFDataCreateWithBytesNoCopy`, `_CFDataDeleteBytes`, `_CFDataFind`
  `_CFDataGetBytePtr`, `_CFDataGetBytes`, `_CFDataGetLength`
  `_CFDataGetMutableBytePtr`, `_CFDataGetTypeID`, `_CFDataIncreaseLength`
  `_CFDataReplaceBytes`, `_CFDataSetLength`, `_CFDateCompare`, `_CFDateCreate`
  `_CFDateGetAbsoluteTime`, `_CFDateGetTimeIntervalSinceDate`
  `_CFDateGetTypeID`, `_CFDictionaryAddValue`, `_CFDictionaryApplyFunction`
  `_CFDictionaryContainsKey`, `_CFDictionaryContainsValue`
  `_CFDictionaryCreate`, `_CFDictionaryCreateCopy`
  `_CFDictionaryCreateMutable`, `_CFDictionaryCreateMutableCopy`
  `_CFDictionaryGetCount`, `_CFDictionaryGetCountOfKey`
  `_CFDictionaryGetCountOfValue`, `_CFDictionaryGetKeyIfPresent`
  `_CFDictionaryGetKeysAndValues`, `_CFDictionaryGetTypeID`
  `_CFDictionaryGetValue`, `_CFDictionaryGetValueIfPresent`
  `_CFDictionaryRemoveAllValues`, `_CFDictionaryRemoveValue`
  `_CFDictionaryReplaceValue`, `_CFDictionarySetValue`, `_CFEqual`
  `_CFErrorCopyDescription`, `_CFErrorCopyFailureReason`
  `_CFErrorCopyRecoverySuggestion`, `_CFErrorCopyUserInfo`, `_CFErrorCreate`
  `_CFErrorCreateWithUserInfoKeysAndValues`, `_CFErrorGetCallBackForDomain`
  `_CFErrorGetCode`, `_CFErrorGetDomain`, `_CFErrorGetTypeID`
  `_CFErrorSetCallBackForDomain`, `_CFGetAllocator`, `_CFGetRetainCount`
  `_CFGetTypeID`, `_CFGetUserName`, `_CFGregorianDateGetAbsoluteTime`
  `_CFGregorianDateIsValid`, `_CFHash`, `_CFHashBytes`, `_CFLog`
  `_CFMachPortCreate`, `_CFMachPortCreateRunLoopSource`
  `_CFMachPortCreateWithPort`, `_CFMachPortGetContext`
  `_CFMachPortGetInvalidationCallBack`, `_CFMachPortGetPort`
  `_CFMachPortGetQueuedMessageCount`, `_CFMachPortGetTypeID`
  `_CFMachPortInvalidate`, `_CFMachPortIsValid`
  `_CFMachPortSetInvalidationCallBack`, `_CFMakeCollectable`
  `_CFMakeUncollectable`, `_CFMergeSortArray`, `_CFMessagePortCreateLocal`
  `_CFMessagePortCreatePerProcessLocal`
  `_CFMessagePortCreatePerProcessRemote`, `_CFMessagePortCreateRemote`
  `_CFMessagePortCreateRunLoopSource`, `_CFMessagePortGetContext`
  `_CFMessagePortGetInvalidationCallBack`, `_CFMessagePortGetName`
  `_CFMessagePortGetTypeID`, `_CFMessagePortInvalidate`
  `_CFMessagePortIsRemote`, `_CFMessagePortIsValid`
  `_CFMessagePortSendRequest`, `_CFMessagePortSetDispatchQueue`
  `_CFMessagePortSetInvalidationCallBack`, `_CFMessagePortSetName`
  `_CFNullGetTypeID`, `_CFNumberCompare`, `_CFNumberCreate`
  `_CFNumberGetByteSize`, `_CFNumberGetType`, `_CFNumberGetTypeID`
  `_CFNumberGetValue`, `_CFNumberIsFloatType`
  `_CFPlugInAddInstanceForFactory`, `_CFPlugInCreate`
  `_CFPlugInFindFactoriesForPlugInType`
  `_CFPlugInFindFactoriesForPlugInTypeInPlugIn`, `_CFPlugInGetBundle`
  `_CFPlugInGetTypeID`, `_CFPlugInInstanceCreate`
  `_CFPlugInInstanceCreateWithInstanceDataSize`
  `_CFPlugInInstanceGetFactoryName`, `_CFPlugInInstanceGetInstanceData`
  `_CFPlugInInstanceGetInterfaceFunctionTable`, `_CFPlugInInstanceGetTypeID`
  `_CFPlugInIsLoadOnDemand`, `_CFPlugInRegisterFactoryFunction`
  `_CFPlugInRegisterFactoryFunctionByName`, `_CFPlugInRegisterPlugInType`
  `_CFPlugInRemoveInstanceForFactory`, `_CFPlugInSetLoadOnDemand`
  `_CFPlugInUnregisterFactory`, `_CFPlugInUnregisterPlugInType`
  `_CFPreferencesAddSuitePreferencesToApp`, `_CFPreferencesAppBooleanValue`
  `_CFPreferencesAppSynchronize`, `_CFPreferencesCopyAppValue`
  `_CFPreferencesCopyApplicationList`, `_CFPreferencesCopyKeyList`
  `_CFPreferencesCopyMultiple`, `_CFPreferencesCopyValue`
  `_CFPreferencesFlushCaches`, `_CFPreferencesGetAppBooleanValue`
  `_CFPreferencesGetAppIntegerValue`
  `_CFPreferencesRemoveSuitePreferencesFromApp`, `_CFPreferencesSetAppValue`
  `_CFPreferencesSetMultiple`, `_CFPreferencesSetValue`
  `_CFPreferencesSynchronize`, `_CFPropertyListCreateData`
  `_CFPropertyListCreateDeepCopy`, `_CFPropertyListCreateFromStream`
  `_CFPropertyListCreateFromXMLData`, `_CFPropertyListCreateWithData`
  `_CFPropertyListCreateWithStream`, `_CFPropertyListCreateXMLData`
  `_CFPropertyListIsValid`, `_CFPropertyListWrite`
  `_CFPropertyListWriteToStream`, `_CFQSortArray`, `_CFReadStreamClose`
  `_CFReadStreamCopyDispatchQueue`, `_CFReadStreamCopyError`
  `_CFReadStreamCopyProperty`, `_CFReadStreamCreate`
  `_CFReadStreamCreateWithBytesNoCopy`, `_CFReadStreamCreateWithData`
  `_CFReadStreamCreateWithFile`, `_CFReadStreamGetBuffer`
  `_CFReadStreamGetError`, `_CFReadStreamGetInfoPointer`
  `_CFReadStreamGetStatus`, `_CFReadStreamGetTypeID`
  `_CFReadStreamHasBytesAvailable`, `_CFReadStreamOpen`, `_CFReadStreamRead`
  `_CFReadStreamScheduleWithRunLoop`, `_CFReadStreamSetClient`
  `_CFReadStreamSetDispatchQueue`, `_CFReadStreamSetProperty`
  `_CFReadStreamSignalEvent`, `_CFReadStreamUnscheduleFromRunLoop`
  `_CFRelease`, `_CFRetain`, `_CFRunLoopAddCommonMode`
  `_CFRunLoopAddObserver`, `_CFRunLoopAddSource`, `_CFRunLoopAddTimer`
  `_CFRunLoopContainsObserver`, `_CFRunLoopContainsSource`
  `_CFRunLoopContainsTimer`, `_CFRunLoopCopyAllModes`
  `_CFRunLoopCopyCurrentMode`, `_CFRunLoopGetCurrent`, `_CFRunLoopGetMain`
  `_CFRunLoopGetNextTimerFireDate`, `_CFRunLoopGetTypeID`
  `_CFRunLoopIsWaiting`, `_CFRunLoopObserverCreate`
  `_CFRunLoopObserverCreateWithHandler`, `_CFRunLoopObserverDoesRepeat`
  `_CFRunLoopObserverGetActivities`, `_CFRunLoopObserverGetContext`
  `_CFRunLoopObserverGetOrder`, `_CFRunLoopObserverGetTypeID`
  `_CFRunLoopObserverInvalidate`, `_CFRunLoopObserverIsValid`
  `_CFRunLoopPerformBlock`, `_CFRunLoopRemoveObserver`
  `_CFRunLoopRemoveSource`, `_CFRunLoopRemoveTimer`, `_CFRunLoopRun`
  `_CFRunLoopRunInMode`, `_CFRunLoopRunSpecific`, `_CFRunLoopSourceCreate`
  `_CFRunLoopSourceGetContext`, `_CFRunLoopSourceGetOrder`
  `_CFRunLoopSourceGetTypeID`, `_CFRunLoopSourceInvalidate`
  `_CFRunLoopSourceIsSignalled`, `_CFRunLoopSourceIsValid`
  `_CFRunLoopSourceSignal`, `_CFRunLoopStop`, `_CFRunLoopTimerCreate`
  `_CFRunLoopTimerCreateWithHandler`, `_CFRunLoopTimerDoesRepeat`
  `_CFRunLoopTimerGetContext`, `_CFRunLoopTimerGetInterval`
  `_CFRunLoopTimerGetNextFireDate`, `_CFRunLoopTimerGetOrder`
  `_CFRunLoopTimerGetTolerance`, `_CFRunLoopTimerGetTypeID`
  `_CFRunLoopTimerInvalidate`, `_CFRunLoopTimerIsValid`
  `_CFRunLoopTimerSetNextFireDate`, `_CFRunLoopTimerSetTolerance`
  `_CFRunLoopWakeUp`, `_CFSetAddValue`, `_CFSetApplyFunction`
  `_CFSetContainsValue`, `_CFSetCreate`, `_CFSetCreateCopy`
  `_CFSetCreateMutable`, `_CFSetCreateMutableCopy`, `_CFSetGetCount`
  `_CFSetGetCountOfValue`, `_CFSetGetTypeID`, `_CFSetGetValue`
  `_CFSetGetValueIfPresent`, `_CFSetGetValues`, `_CFSetRemoveAllValues`
  `_CFSetRemoveValue`, `_CFSetReplaceValue`, `_CFSetSetValue`, `_CFShow`
  `_CFShowStr`, `_CFSocketConnectToAddress`, `_CFSocketCopyAddress`
  `_CFSocketCopyPeerAddress`, `_CFSocketCopyRegisteredSocketSignature`
  `_CFSocketCopyRegisteredValue`, `_CFSocketCreate`
  `_CFSocketCreateConnectedToSocketSignature`, `_CFSocketCreateRunLoopSource`
  `_CFSocketCreateWithNative`, `_CFSocketCreateWithSocketSignature`
  `_CFSocketDisableCallBacks`, `_CFSocketEnableCallBacks`
  `_CFSocketGetContext`, `_CFSocketGetDefaultNameRegistryPortNumber`
  `_CFSocketGetNative`, `_CFSocketGetSocketFlags`, `_CFSocketGetTypeID`
  `_CFSocketInvalidate`, `_CFSocketIsValid`
  `_CFSocketRegisterSocketSignature`, `_CFSocketRegisterValue`
  `_CFSocketSendData`, `_CFSocketSetAddress`
  `_CFSocketSetDefaultNameRegistryPortNumber`, `_CFSocketSetSocketFlags`
  `_CFSocketUnregister`, `_CFSortIndexes`, `_CFStorageApplyBlock`
  `_CFStorageApplyFunction`, `_CFStorageCreate`
  `_CFStorageCreateWithSubrange`, `_CFStorageDeleteValues`
  `_CFStorageGetConstValueAtIndex`, `_CFStorageGetCount`
  `_CFStorageGetTypeID`, `_CFStorageGetValueAtIndex`, `_CFStorageGetValues`
  `_CFStorageInsertValues`, `_CFStorageReplaceValues`
  `_CFStreamCreatePairWithPeerSocketSignature`
  `_CFStreamCreatePairWithSocket`, `_CFStreamCreatePairWithSocketToHost`
  `_CFStringAppend`, `_CFStringAppendCString`, `_CFStringAppendCharacters`
  `_CFStringAppendFormat`, `_CFStringAppendFormatAndArguments`
  `_CFStringAppendPascalString`, `_CFStringCapitalize`, `_CFStringCompare`
  `_CFStringCompareWithOptions`, `_CFStringCompareWithOptionsAndLocale`
  `_CFStringCreateArrayBySeparatingStrings`
  `_CFStringCreateArrayWithFindResults`, `_CFStringCreateByCombiningStrings`
  `_CFStringCreateCopy`, `_CFStringCreateExternalRepresentation`
  `_CFStringCreateFromExternalRepresentation`, `_CFStringCreateMutable`
  `_CFStringCreateMutableCopy`
  `_CFStringCreateMutableWithExternalCharactersNoCopy`
  `_CFStringCreateWithBytes`, `_CFStringCreateWithBytesNoCopy`
  `_CFStringCreateWithCString`, `_CFStringCreateWithCStringNoCopy`
  `_CFStringCreateWithCharacters`, `_CFStringCreateWithCharactersNoCopy`
  `_CFStringCreateWithFileSystemRepresentation`, `_CFStringCreateWithFormat`
  `_CFStringCreateWithFormatAndArguments`, `_CFStringCreateWithPascalString`
  `_CFStringCreateWithPascalStringNoCopy`, `_CFStringCreateWithSubstring`
  `_CFStringDelete`, `_CFStringEncodingBytesToUnicode`
  `_CFStringEncodingIsValidCombiningCharacterForLatin1`
  `_CFStringEncodingPrecomposeLatinCharacter`
  `_CFStringEncodingRegisterFallbackProcedures`
  `_CFStringEncodingUnicodeToBytes`, `_CFStringFileSystemEncoding`
  `_CFStringFind`, `_CFStringFindAndReplace`, `_CFStringFindCharacterFromSet`
  `_CFStringFindWithOptions`, `_CFStringFindWithOptionsAndLocale`
  `_CFStringFold`, `_CFStringGetBytes`, `_CFStringGetCString`
  `_CFStringGetCStringPtr`, `_CFStringGetCharacterAtIndex`
  `_CFStringGetCharacters`, `_CFStringGetCharactersPtr`
  `_CFStringGetDoubleValue`, `_CFStringGetFastestEncoding`
  `_CFStringGetFileSystemRepresentation`, `_CFStringGetIntValue`
  `_CFStringGetLength`, `_CFStringGetLineBounds`
  `_CFStringGetMaximumSizeForEncoding`
  `_CFStringGetMaximumSizeOfFileSystemRepresentation`
  `_CFStringGetParagraphBounds`, `_CFStringGetPascalString`
  `_CFStringGetPascalStringPtr`, `_CFStringGetRangeOfCharacterClusterAtIndex`
  `_CFStringGetRangeOfComposedCharactersAtIndex`
  `_CFStringGetSmallestEncoding`, `_CFStringGetSystemEncoding`
  `_CFStringGetTypeID`, `_CFStringHasPrefix`, `_CFStringHasSuffix`
  `_CFStringHashCString`, `_CFStringHashCharacters`
  `_CFStringHashISOLatin1CString`, `_CFStringHashNSString`, `_CFStringInsert`
  `_CFStringLowercase`, `_CFStringNormalize`, `_CFStringPad`
  `_CFStringReplace`, `_CFStringReplaceAll`
  `_CFStringSetExternalCharactersNoCopy`, `_CFStringTrim`
  `_CFStringTrimWhitespace`, `_CFStringUppercase`, `_CFTreeAppendChild`
  `_CFTreeApplyFunctionToChildren`, `_CFTreeCreate`, `_CFTreeFindRoot`
  `_CFTreeGetChildAtIndex`, `_CFTreeGetChildCount`, `_CFTreeGetChildren`
  `_CFTreeGetContext`, `_CFTreeGetFirstChild`, `_CFTreeGetNextSibling`
  `_CFTreeGetParent`, `_CFTreeGetTypeID`, `_CFTreeInsertSibling`
  `_CFTreePrependChild`, `_CFTreeRemove`, `_CFTreeRemoveAllChildren`
  `_CFTreeSetContext`, `_CFTreeSortChildren`, `_CFTypeGetTypeID`
  `_CFURLCanBeDecomposed`, `_CFURLCopyAbsoluteURL`, `_CFURLCopyFileSystemPath`
  `_CFURLCopyFragment`, `_CFURLCopyHostName`, `_CFURLCopyLastPathComponent`
  `_CFURLCopyNetLocation`, `_CFURLCopyParameterString`, `_CFURLCopyPassword`
  `_CFURLCopyPath`, `_CFURLCopyPathExtension`, `_CFURLCopyQueryString`
  `_CFURLCopyResourceSpecifier`, `_CFURLCopyScheme`, `_CFURLCopyStrictPath`
  `_CFURLCopyUserName`, `_CFURLCreateAbsoluteURLWithBytes`
  `_CFURLCreateCopyAppendingPathComponent`
  `_CFURLCreateCopyAppendingPathExtension`
  `_CFURLCreateCopyDeletingLastPathComponent`
  `_CFURLCreateCopyDeletingPathExtension`, `_CFURLCreateData`
  `_CFURLCreateDataAndPropertiesFromResource`, `_CFURLCreateFilePathURL`
  `_CFURLCreateFileReferenceURL`, `_CFURLCreateFromFileSystemRepresentation`
  `_CFURLCreateFromFileSystemRepresentationRelativeToBase`
  `_CFURLCreatePropertyFromResource`
  `_CFURLCreateStringByAddingPercentEscapes`
  `_CFURLCreateStringByReplacingPercentEscapes`
  `_CFURLCreateStringByReplacingPercentEscapesUsingEncoding`
  `_CFURLCreateStringWithFileSystemPath`, `_CFURLCreateWithBytes`
  `_CFURLCreateWithFileSystemPath`
  `_CFURLCreateWithFileSystemPathRelativeToBase`, `_CFURLCreateWithString`
  `_CFURLDestroyResource`, `_CFURLEnumeratorCreateForDirectoryURL`
  `_CFURLEnumeratorCreateForMountedVolumes`
  `_CFURLEnumeratorGetDescendentLevel`, `_CFURLEnumeratorGetNextURL`
  `_CFURLEnumeratorGetSourceDidChange`, `_CFURLEnumeratorGetTypeID`
  `_CFURLEnumeratorSkipDescendents`, `_CFURLGetBaseURL`
  `_CFURLGetByteRangeForComponent`, `_CFURLGetBytes`
  `_CFURLGetFileSystemRepresentation`, `_CFURLGetPortNumber`
  `_CFURLGetString`, `_CFURLGetTypeID`, `_CFURLHasDirectoryPath`
  `_CFURLIsFileReferenceURL`, `_CFURLWriteDataAndPropertiesToResource`
  `_CFUUIDCreate`, `_CFUUIDCreateFromString`, `_CFUUIDCreateFromUUIDBytes`
  `_CFUUIDCreateString`, `_CFUUIDCreateWithBytes`
  `_CFUUIDGetConstantUUIDWithBytes`, `_CFUUIDGetTypeID`, `_CFUUIDGetUUIDBytes`
  `_CFUniCharDecompose`, `_CFUniCharDecomposeCharacter`
  `_CFUniCharFillDestinationBuffer`, `_CFUniCharGetBitmapPtrForPlane`
  `_CFUniCharGetUnicodePropertyDataForPlane`, `_CFUniCharIsMemberOf`
  `_CFUniCharMapCaseTo`, `_CFUniCharMapTo`, `_CFUniCharPrecompose`
  `_CFUniCharPrioritySort`, `_CFUserNotificationCancel`
  `_CFUserNotificationCreate`, `_CFUserNotificationCreateRunLoopSource`
  `_CFUserNotificationDisplayAlert`, `_CFUserNotificationDisplayNotice`
  `_CFUserNotificationGetResponseDictionary`
  `_CFUserNotificationGetResponseValue`, `_CFUserNotificationGetTypeID`
  `_CFUserNotificationReceiveResponse`, `_CFUserNotificationUpdate`
  `_CFWriteStreamCanAcceptBytes`, `_CFWriteStreamClose`
  `_CFWriteStreamCopyDispatchQueue`, `_CFWriteStreamCopyError`
  `_CFWriteStreamCopyProperty`, `_CFWriteStreamCreate`
  `_CFWriteStreamCreateWithAllocatedBuffers`, `_CFWriteStreamCreateWithBuffer`
  `_CFWriteStreamCreateWithFile`, `_CFWriteStreamGetError`
  `_CFWriteStreamGetInfoPointer`, `_CFWriteStreamGetStatus`
  `_CFWriteStreamGetTypeID`, `_CFWriteStreamOpen`
  `_CFWriteStreamScheduleWithRunLoop`, `_CFWriteStreamSetClient`
  `_CFWriteStreamSetDispatchQueue`, `_CFWriteStreamSetProperty`
  `_CFWriteStreamSignalEvent`, `_CFWriteStreamUnscheduleFromRunLoop`
  `_CFWriteStreamWrite`, `_CFXMLCreateStringByEscapingEntities`
  `_CFXMLCreateStringByUnescapingEntities`, `_CFXMLNodeCreate`
  `_CFXMLNodeCreateCopy`, `_CFXMLNodeGetInfoPtr`, `_CFXMLNodeGetString`
  `_CFXMLNodeGetTypeCode`, `_CFXMLNodeGetTypeID`, `_CFXMLNodeGetVersion`
  `_CFXMLParserAbort`, `_CFXMLParserCopyErrorDescription`
  `_CFXMLParserCreate`, `_CFXMLParserCreateWithDataFromURL`
  `_CFXMLParserGetCallBacks`, `_CFXMLParserGetContext`
  `_CFXMLParserGetDocument`, `_CFXMLParserGetLineNumber`
  `_CFXMLParserGetLocation`, `_CFXMLParserGetSourceURL`
  `_CFXMLParserGetStatusCode`, `_CFXMLParserGetTypeID`, `_CFXMLParserParse`
  `_CFXMLTreeCreateFromData`, `_CFXMLTreeCreateFromDataWithError`
  `_CFXMLTreeCreateWithDataFromURL`, `_CFXMLTreeCreateWithNode`
  `_CFXMLTreeCreateXMLData`, `_CFXMLTreeGetNode`
  `__CFApplicationPreferencesAddDomain`
  `__CFApplicationPreferencesAddSuitePreferences`
  `__CFApplicationPreferencesContainsDomain`
  `__CFApplicationPreferencesContainsDomainNoLock`
  `__CFApplicationPreferencesCopyRepresentation`
  `__CFApplicationPreferencesCreateWithUser`
  `__CFApplicationPreferencesDomainHasChanged`
  `__CFApplicationPreferencesRemove`, `__CFApplicationPreferencesRemoveDomain`
  `__CFApplicationPreferencesRemoveSuitePreferences`
  `__CFApplicationPreferencesSearchDownToDomain`
  `__CFApplicationPreferencesSet`, `__CFApplicationPreferencesSetCacheForApp`
  `__CFApplicationPreferencesSetStandardSearchList`
  `__CFApplicationPreferencesSynchronize`, `__CFApplicationPreferencesUpdate`
  `__CFArgc`, `__CFArgv`, `__CFArrayCheckAndGetValueAtIndex`
  `__CFArrayFastEnumeration`, `__CFArrayReplaceValues`, `__CFArraySetCapacity`
  `__CFBagFastEnumeration`, `__CFBagGetKVOBit`, `__CFBagIsMutable`
  `__CFBagSetCapacity`, `__CFBagSetKVOBit`, `__CFBigNumAdd`
  `__CFBigNumCompare`, `__CFBigNumCopyDescription`, `__CFBigNumFromCString`
  `__CFBigNumGetInt128`, `__CFBigNumGetInt16`, `__CFBigNumGetInt32`
  `__CFBigNumGetInt64`, `__CFBigNumGetInt8`, `__CFBigNumGetUInt128`
  `__CFBigNumGetUInt16`, `__CFBigNumGetUInt32`, `__CFBigNumGetUInt64`
  `__CFBigNumGetUInt8`, `__CFBigNumInitWithBytes`
  `__CFBigNumInitWithCFNumber`, `__CFBigNumInitWithInt128`
  `__CFBigNumInitWithInt16`, `__CFBigNumInitWithInt32`
  `__CFBigNumInitWithInt64`, `__CFBigNumInitWithInt8`
  `__CFBigNumInitWithUInt128`, `__CFBigNumInitWithUInt16`
  `__CFBigNumInitWithUInt32`, `__CFBigNumInitWithUInt64`
  `__CFBigNumInitWithUInt8`, `__CFBigNumNeg`, `__CFBigNumSub`
  `__CFBigNumToCString`, `__CFBundleCopyAllBundles`
  `__CFBundleCopyAppStoreReceiptURL`
  `__CFBundleCopyBundleURLForExecutableURL`
  `__CFBundleCopyExecutableURLInDirectory`
  `__CFBundleCopyFileTypeForFileData`, `__CFBundleCopyFileTypeForFileURL`
  `__CFBundleCopyFindResources`, `__CFBundleCopyFrameworkURLForExecutablePath`
  `__CFBundleCopyInfoPlistURL`, `__CFBundleCopyMainBundleExecutableURL`
  `__CFBundleCopyOtherExecutableURLInDirectory`
  `__CFBundleCopyPrivateFrameworksURL`, `__CFBundleCopyResourceURLForLanguage`
  `__CFBundleCopyResourceURLsOfTypeForLanguage`
  `__CFBundleCopySharedFrameworksURL`, `__CFBundleCopySharedSupportURL`
  `__CFBundleCreateError`, `__CFBundleCreateFilteredInfoPlist`
  `__CFBundleCreateFilteredLocalizedInfoPlist`
  `__CFBundleCreateIfLooksLikeBundle`, `__CFBundleCreateIfMightBeBundle`
  `__CFBundleCreateWithExecutableURLIfLooksLikeBundle`
  `__CFBundleCreateWithExecutableURLIfMightBeBundle`
  `__CFBundleDlfcnPreflight`, `__CFBundleFlushBundleCaches`
  `__CFBundleFlushCaches`, `__CFBundleFlushCachesForURL`
  `__CFBundleGetCFMFunctionPointerForName`
  `__CFBundleGetCFMFunctionPointersForNames`, `__CFBundleGetCurrentPlatform`
  `__CFBundleGetExistingBundleWithBundleURL`, `__CFBundleGetHasChanged`
  `__CFBundleGetLocalInfoDictionary`
  `__CFBundleGetMainBundleIfLooksLikeBundle`
  `__CFBundleGetPackageInfoInDirectory`, `__CFBundleGetStringsFilesShared`
  `__CFBundleGetSupportedPlatforms`, `__CFBundleGetValueForInfoKey`
  `__CFBundleLoadExecutableAndReturnError`
  `__CFBundleMainBundleInfoDictionaryComesFromResourceFork`
  `__CFBundleSetCFMConnectionID`, `__CFBundleSetStringsFilesShared`
  `__CFBundleURLLooksLikeBundle`, `__CFCharacterSetCreateKeyedCodingString`
  `__CFCharacterSetGetKeyedCodingBuiltinType`
  `__CFCharacterSetGetKeyedCodingRange`, `__CFCharacterSetGetKeyedCodingType`
  `__CFCharacterSetIsInverted`, `__CFCharacterSetSetIsInverted`
  `__CFCopyServerVersionDictionary`, `__CFCopySystemVersionDictionary`
  `__CFDataFindBytes`, `__CFDeallocateApplicationPreferences`
  `__CFDictionaryFastEnumeration`, `__CFDictionaryGetKVOBit`
  `__CFDictionaryIsMutable`, `__CFDictionarySetCapacity`
  `__CFDictionarySetKVOBit`, `__CFDiscorporateMemoryAllocate`
  `__CFDiscorporateMemoryDeallocate`, `__CFDiscorporateMemoryDematerialize`
  `__CFDiscorporateMemoryMaterialize`, `__CFEnableZombies`
  `__CFErrorCreateDebugDescription`, `__CFErrorCreateLocalizedDescription`
  `__CFErrorCreateLocalizedFailureReason`
  `__CFErrorCreateLocalizedRecoverySuggestion`
  `__CFExecutableLinkedOnOrAfter`, `__CFGetAlternatePlatformName`
  `__CFGetPlatformName`, `__CFGetProcessPath`, `__CFGetProductName`
  `__CFGetProgname`, `__CFGetTSD`, `__CFIsDeallocating`, `__CFIsObjC`
  `__CFKeyedArchiverUIDCreate`, `__CFKeyedArchiverUIDGetTypeID`
  `__CFKeyedArchiverUIDGetValue`, `__CFLogvEx`, `__CFLogvEx2`
  `__CFMachPortCreateWithPort2`, `__CFMachPortInstallNotifyPort`
  `__CFMainPThread`, `__CFMessagePortCreateLocalEx`
  `__CFNumberCreateWithBigNum`, `__CFNumberGetType2`
  `__CFPreferencesDomainCreate`, `__CFPreferencesDomainCreateValueForKey`
  `__CFPreferencesDomainDeepCopyDictionary`, `__CFPreferencesDomainExists`
  `__CFPreferencesDomainSet`, `__CFPreferencesDomainSetDictionary`
  `__CFPreferencesStandardDomain`, `__CFPrintForDebugger`, `__CFProcessPath`
  `__CFPropertyListCreateFiltered`, `__CFPropertyListCreateFromXMLData`
  `__CFPropertyListCreateFromXMLString`
  `__CFPropertyListCreateFromXMLStringError`
  `__CFPropertyListCreateSingleValue`, `__CFPropertyListCreateXMLData`
  `__CFPropertyListCreateXMLDataWithExtras`
  `__CFPropertyListMissingSemicolon`
  `__CFPropertyListMissingSemicolonOrValue`, `__CFReadStreamClearEvent`
  `__CFReadStreamCopyRunLoopsAndModes`
  `__CFReadStreamCreateFromFileDescriptor`, `__CFReadStreamGetClient`
  `__CFReadStreamGetRunLoopsAndModes`, `__CFReadStreamSignalEventDelayed`
  `__CFRunLoop01`, `__CFRunLoopFinished`, `__CFRunLoopGet0`
  `__CFRunLoopGet0b`, `__CFRunLoopGet1`, `__CFRunLoopGet2`, `__CFRunLoopGet2b`
  `__CFRunLoopModeContainsMode`, `__CFRunLoopSetCurrent`
  `__CFRunLoopStopMode`, `__CFRuntimeCreateInstance`
  `__CFRuntimeGetClassWithTypeID`, `__CFRuntimeInitStaticInstance`
  `__CFRuntimeRegisterClass`, `__CFRuntimeSetCFMPresent`
  `__CFRuntimeSetInstanceTypeID`, `__CFRuntimeUnregisterClassWithTypeID`
  `__CFSetFastEnumeration`, `__CFSetGetKVOBit`, `__CFSetIsMutable`
  `__CFSetProductName`, `__CFSetSetCapacity`, `__CFSetSetKVOBit`, `__CFSetTSD`
  `__CFSocketStreamGetAuthenticatesServerCertificateDefault`
  `__CFSocketStreamPairSetAuthenticatesServerCertificate`
  `__CFSocketStreamSetAuthenticatesServerCertificateDefault`
  `__CFStorageFastEnumeration`, `__CFStreamGetInfoPointer`
  `__CFStreamInstanceSize`, `__CFStreamSetInfoPointer`
  `__CFStreamSourceScheduleWithAllRunLoops`
  `__CFStreamSourceScheduleWithRunLoop`
  `__CFStreamSourceUncheduleFromAllRunLoops`
  `__CFStreamSourceUnscheduleFromRunLoop`
  `__CFStringAppendFormatAndArgumentsAux`
  `__CFStringAppendFormatAndArgumentsAux2`
  `__CFStringCheckAndGetCharacterAtIndex`, `__CFStringCheckAndGetCharacters`
  `__CFStringCreateWithBytesNoCopy`
  `__CFStringCreateWithFormatAndArgumentsAux`
  `__CFStringCreateWithFormatAndArgumentsAux2`
  `__CFStringEncodingSetForceASCIICompatibility`
  `__CFStringGetFileSystemRepresentation`
  `__CFStringGetInstallationEncodingAndRegion`, `__CFStringGetLength2`
  `__CFStringGetUserDefaultEncoding`, `__CFStringSaveUserDefaultEncoding`
  `__CFStringSetCompatibility`, `__CFSuddenTerminationDisable`
  `__CFSuddenTerminationDisablingCount`, `__CFSuddenTerminationEnable`
  `__CFSuddenTerminationExitIfTerminationEnabled`
  `__CFSuddenTerminationExitWhenTerminationEnabled`, `__CFTryRetain`
  `__CFURLCopyComponents`, `__CFURLCopyPropertyListRepresentation`
  `__CFURLCreateCurrentDirectoryURL`, `__CFURLCreateFromComponents`
  `__CFURLCreateFromPropertyListRepresentation`, `__CFURLGetEncoding`
  `__CFURLIsFileReferenceURL`, `__CFURLIsFileURL`
  `__CFWriteStreamCopyRunLoopsAndModes`
  `__CFWriteStreamCreateFromFileDescriptor`, `__CFWriteStreamGetClient`
  `__CFWriteStreamGetRunLoopsAndModes`, `__CFWriteStreamSignalEventDelayed`
  `___CFArgStuff`, `___CFBinaryPlistCreateObject`
  `___CFBinaryPlistGetOffsetForValueFromArray2`
  `___CFBinaryPlistGetOffsetForValueFromDictionary3`
  `___CFBinaryPlistGetTopLevelInfo`, `___CFBinaryPlistWrite`
  `___CFBinaryPlistWriteToStream`, `___CFBinaryPlistWriteToStreamWithEstimate`
  `___CFBinaryPlistWriteToStreamWithOptions`, `___CFCharToUniCharFunc`
  `___CFConstantStringClassReference`, `___CFConstantStringClassReferencePtr`
  `___CFDefaultEightBitStringEncoding`, `___CFDoExternRefOperation`
  `___CFGenericTypeID`, `___CFInitialize`, `___CFOAInitialize`, `___CFOASafe`
  `___CFObjCIsCollectable`, `___CFObjectAllocRecordAllocationFunction`
  `___CFObjectAllocSetLastAllocEventNameFunction`
  `___CFPreferencesShouldWriteXML`, `___CFRangeMake`
  `___CFRecordAllocationEvent`, `___CFSetLastAllocationEventName`
  `___CFSocketEnableCallBacks`, `___CFSocketGetBytesAvailable`
  `___CFSocketRead`, `___CFSocketSetSocketReadBufferAttrs`
  `___CFStorageGetCapacity`, `___CFStorageGetValueSize`
  `___CFStorageSetAlwaysFrozen`, `___CFStringAppendBytes`
  `___CFStringCheckAndReplace`, `___CFStringComputeEightBitStringEncoding`
  `___CFStringCreateImmutableFunnel2`, `___CFStringDecodeByteStream2`
  `___CFStringDecodeByteStream3`, `___CFStringEncodeByteStream`
  `___CFStringHash`, `___CFStringIsEightBit`, `___CFStringMakeConstantString`
  `___CFStringNoteErrors`, `___CFURLReservedPtr`, `___CFURLResourceInfoPtr`
  `___CFURLSetReservedPtr`, `___CFURLSetResourceInfoPtr`, `___HALT`
  `___kCFSocketRegistryRequestRunLoopMode`, `___kCFVolatileDomainCallBacks`
  `__kCFBundleAllowMixedLocalizationsKey`, `__kCFBundleCFMLoadAsBundleKey`
  `__kCFBundleDisplayNameKey`, `__kCFBundleDocumentTypesKey`
  `__kCFBundleExecutablePathKey`, `__kCFBundleGetInfoHTMLKey`
  `__kCFBundleGetInfoStringKey`, `__kCFBundleIconFileKey`
  `__kCFBundleInfoPlistURLKey`, `__kCFBundleNumericVersionKey`
  `__kCFBundleOldDocumentTypesKey`, `__kCFBundleOldExecutableKey`
  `__kCFBundleOldIconFileKey`, `__kCFBundleOldInfoDictionaryVersionKey`
  `__kCFBundleOldNameKey`, `__kCFBundleOldShortVersionStringKey`
  `__kCFBundleOldTypeExtensions1Key`, `__kCFBundleOldTypeExtensions2Key`
  `__kCFBundleOldTypeIconFileKey`, `__kCFBundleOldTypeNameKey`
  `__kCFBundleOldTypeOSTypesKey`, `__kCFBundleOldTypeRoleKey`
  `__kCFBundlePackageTypeKey`, `__kCFBundlePrincipalClassKey`
  `__kCFBundleRawInfoPlistURLKey`, `__kCFBundleResourceSpecificationKey`
  `__kCFBundleResourcesFileMappedKey`, `__kCFBundleShortVersionStringKey`
  `__kCFBundleSignatureKey`, `__kCFBundleSupportedPlatformsKey`
  `__kCFBundleTypeExtensionsKey`, `__kCFBundleTypeIconFileKey`
  `__kCFBundleTypeMIMETypesKey`, `__kCFBundleTypeNameKey`
  `__kCFBundleTypeOSTypesKey`, `__kCFBundleTypeRoleKey`
  `__kCFBundleURLIconFileKey`, `__kCFBundleURLNameKey`
  `__kCFBundleURLSchemesKey`, `__kCFBundleURLTypesKey`
  `__kCFStreamPropertySocketSecurityAuthenticatesServerCertificate`
  `__kCFSystemVersionBuildStringKey`, `__kCFSystemVersionBuildVersionKey`
  `__kCFSystemVersionProductCopyrightKey`, `__kCFSystemVersionProductNameKey`
  `__kCFSystemVersionProductUserVisibleVersionKey`
  `__kCFSystemVersionProductVersionExtraKey`
  `__kCFSystemVersionProductVersionKey`
  `__kCFSystemVersionProductVersionStringKey`
  `_kCFAbsoluteTimeIntervalSince1904`, `_kCFAbsoluteTimeIntervalSince1970`
  `_kCFAllocatorDefault`, `_kCFAllocatorDefaultGCRefZero`
  `_kCFAllocatorMalloc`, `_kCFAllocatorMallocZone`, `_kCFAllocatorNull`
  `_kCFAllocatorSystemDefault`, `_kCFAllocatorSystemDefaultGCRefZero`
  `_kCFAllocatorUseContext`, `_kCFBooleanFalse`, `_kCFBooleanTrue`
  `_kCFBundleDevelopmentRegionKey`, `_kCFBundleExecutableKey`
  `_kCFBundleIdentifierKey`, `_kCFBundleInfoDictionaryVersionKey`
  `_kCFBundleLocalizationsKey`, `_kCFBundleNameKey`, `_kCFBundleVersionKey`
  `_kCFCalendarIdentifierBuddhist`, `_kCFCalendarIdentifierChinese`
  `_kCFCalendarIdentifierCoptic`, `_kCFCalendarIdentifierEthiopicAmeteAlem`
  `_kCFCalendarIdentifierEthiopicAmeteMihret`
  `_kCFCalendarIdentifierGregorian`, `_kCFCalendarIdentifierHebrew`
  `_kCFCalendarIdentifierISO8601`, `_kCFCalendarIdentifierIndian`
  `_kCFCalendarIdentifierIslamic`, `_kCFCalendarIdentifierIslamicCivil`
  `_kCFCalendarIdentifierIslamicTabular`
  `_kCFCalendarIdentifierIslamicUmmAlQura`, `_kCFCalendarIdentifierJapanese`
  `_kCFCalendarIdentifierPersian`, `_kCFCalendarIdentifierRepublicOfChina`
  `_kCFCopyStringBagCallBacks`, `_kCFCopyStringDictionaryKeyCallBacks`
  `_kCFCopyStringSetCallBacks`, `_kCFCoreFoundationVersionNumber`
  `_kCFCoreFoundationVersionString`, `_kCFDataURLDataLength`
  `_kCFDataURLMimeType`, `_kCFDataURLTextEncodingName`
  `_kCFDateFormatterAMSymbolKey`, `_kCFDateFormatterAmbiguousYearStrategyKey`
  `_kCFDateFormatterCalendarIdentifierKey`, `_kCFDateFormatterCalendarKey`
  `_kCFDateFormatterDefaultDateKey`, `_kCFDateFormatterDefaultFormatKey`
  `_kCFDateFormatterDoesRelativeDateFormattingKey`
  `_kCFDateFormatterEraSymbolsKey`, `_kCFDateFormatterGregorianStartDateKey`
  `_kCFDateFormatterIsLenientKey`, `_kCFDateFormatterLongEraSymbolsKey`
  `_kCFDateFormatterMonthSymbolsKey`, `_kCFDateFormatterPMSymbolKey`
  `_kCFDateFormatterQuarterSymbolsKey`
  `_kCFDateFormatterShortMonthSymbolsKey`
  `_kCFDateFormatterShortQuarterSymbolsKey`
  `_kCFDateFormatterShortStandaloneMonthSymbolsKey`
  `_kCFDateFormatterShortStandaloneQuarterSymbolsKey`
  `_kCFDateFormatterShortStandaloneWeekdaySymbolsKey`
  `_kCFDateFormatterShortWeekdaySymbolsKey`
  `_kCFDateFormatterStandaloneMonthSymbolsKey`
  `_kCFDateFormatterStandaloneQuarterSymbolsKey`
  `_kCFDateFormatterStandaloneWeekdaySymbolsKey`
  `_kCFDateFormatterTimeZoneKey`, `_kCFDateFormatterTwoDigitStartDateKey`
  `_kCFDateFormatterUsesCharacterDirectionKey`
  `_kCFDateFormatterVeryShortMonthSymbolsKey`
  `_kCFDateFormatterVeryShortStandaloneMonthSymbolsKey`
  `_kCFDateFormatterVeryShortStandaloneWeekdaySymbolsKey`
  `_kCFDateFormatterVeryShortWeekdaySymbolsKey`
  `_kCFDateFormatterWeekdaySymbolsKey`, `_kCFEmptyString`
  `_kCFErrorDebugDescriptionKey`, `_kCFErrorDescriptionKey`
  `_kCFErrorDomainCocoa`, `_kCFErrorDomainMach`, `_kCFErrorDomainOSStatus`
  `_kCFErrorDomainPOSIX`, `_kCFErrorFilePathKey`
  `_kCFErrorLocalizedDescriptionKey`, `_kCFErrorLocalizedFailureReasonKey`
  `_kCFErrorLocalizedRecoverySuggestionKey`, `_kCFErrorURLKey`
  `_kCFErrorUnderlyingErrorKey`, `_kCFFileURLDirectoryContents`
  `_kCFFileURLExists`, `_kCFFileURLLastModificationTime`
  `_kCFFileURLPOSIXMode`, `_kCFFileURLSize`, `_kCFHTTPURLStatusCode`
  `_kCFHTTPURLStatusLine`, `_kCFLocaleAlternateQuotationBeginDelimiterKey`
  `_kCFLocaleAlternateQuotationEndDelimiterKey`
  `_kCFLocaleCalendarIdentifierKey`, `_kCFLocaleCalendarKey`
  `_kCFLocaleCollationIdentifierKey`, `_kCFLocaleCollatorIdentifierKey`
  `_kCFLocaleCountryCodeKey`, `_kCFLocaleCurrencyCodeKey`
  `_kCFLocaleCurrencySymbolKey`, `_kCFLocaleDecimalSeparatorKey`
  `_kCFLocaleExemplarCharacterSetKey`, `_kCFLocaleGroupingSeparatorKey`
  `_kCFLocaleIdentifierKey`, `_kCFLocaleLanguageCodeKey`
  `_kCFLocaleMeasurementSystemKey`, `_kCFLocaleQuotationBeginDelimiterKey`
  `_kCFLocaleQuotationEndDelimiterKey`, `_kCFLocaleScriptCodeKey`
  `_kCFLocaleUsesMetricSystemKey`, `_kCFLocaleVariantCodeKey`, `_kCFNull`
  `_kCFNumberFormatterAlwaysShowDecimalSeparatorKey`
  `_kCFNumberFormatterCurrencyCodeKey`
  `_kCFNumberFormatterCurrencyDecimalSeparatorKey`
  `_kCFNumberFormatterCurrencyGroupingSeparatorKey`
  `_kCFNumberFormatterCurrencySymbolKey`
  `_kCFNumberFormatterDecimalSeparatorKey`
  `_kCFNumberFormatterDefaultFormatKey`
  `_kCFNumberFormatterExponentSymbolKey`, `_kCFNumberFormatterFormatWidthKey`
  `_kCFNumberFormatterGroupingSeparatorKey`
  `_kCFNumberFormatterGroupingSizeKey`, `_kCFNumberFormatterInfinitySymbolKey`
  `_kCFNumberFormatterInternationalCurrencySymbolKey`
  `_kCFNumberFormatterIsLenientKey`, `_kCFNumberFormatterMaxFractionDigitsKey`
  `_kCFNumberFormatterMaxIntegerDigitsKey`
  `_kCFNumberFormatterMaxSignificantDigitsKey`
  `_kCFNumberFormatterMinFractionDigitsKey`
  `_kCFNumberFormatterMinIntegerDigitsKey`
  `_kCFNumberFormatterMinSignificantDigitsKey`
  `_kCFNumberFormatterMinusSignKey`, `_kCFNumberFormatterMultiplierKey`
  `_kCFNumberFormatterNaNSymbolKey`, `_kCFNumberFormatterNegativePrefixKey`
  `_kCFNumberFormatterNegativeSuffixKey`
  `_kCFNumberFormatterPaddingCharacterKey`
  `_kCFNumberFormatterPaddingPositionKey`
  `_kCFNumberFormatterPerMillSymbolKey`, `_kCFNumberFormatterPercentSymbolKey`
  `_kCFNumberFormatterPlusSignKey`, `_kCFNumberFormatterPositivePrefixKey`
  `_kCFNumberFormatterPositiveSuffixKey`
  `_kCFNumberFormatterRoundingIncrementKey`
  `_kCFNumberFormatterRoundingModeKey`
  `_kCFNumberFormatterSecondaryGroupingSizeKey`
  `_kCFNumberFormatterUseGroupingSeparatorKey`
  `_kCFNumberFormatterUseSignificantDigitsKey`
  `_kCFNumberFormatterUsesCharacterDirectionKey`
  `_kCFNumberFormatterZeroSymbolKey`, `_kCFNumberNaN`
  `_kCFNumberNegativeInfinity`, `_kCFNumberPositiveInfinity`
  `_kCFPlugInDynamicRegisterFunctionKey`, `_kCFPlugInDynamicRegistrationKey`
  `_kCFPlugInFactoriesKey`, `_kCFPlugInTypesKey`
  `_kCFPlugInUnloadFunctionKey`, `_kCFPreferencesAnyApplication`
  `_kCFPreferencesAnyHost`, `_kCFPreferencesAnyUser`
  `_kCFPreferencesCurrentApplication`, `_kCFPreferencesCurrentHost`
  `_kCFPreferencesCurrentUser`, `_kCFRunLoopCommonModes`
  `_kCFRunLoopDefaultMode`, `_kCFSocketCommandKey`, `_kCFSocketErrorKey`
  `_kCFSocketNameKey`, `_kCFSocketRegisterCommand`, `_kCFSocketResultKey`
  `_kCFSocketRetrieveCommand`, `_kCFSocketValueKey`
  `_kCFStreamErrorDomainSOCKS`, `_kCFStreamErrorDomainSSL`
  `_kCFStreamPropertyAppendToFile`
  `_kCFStreamPropertyAutoErrorOnSystemChange`, `_kCFStreamPropertyDataWritten`
  `_kCFStreamPropertyFileCurrentOffset`, `_kCFStreamPropertySOCKSPassword`
  `_kCFStreamPropertySOCKSProxy`, `_kCFStreamPropertySOCKSProxyHost`
  `_kCFStreamPropertySOCKSProxyPort`, `_kCFStreamPropertySOCKSUser`
  `_kCFStreamPropertySOCKSVersion`
  `_kCFStreamPropertyShouldCloseNativeSocket`
  `_kCFStreamPropertySocketNativeHandle`
  `_kCFStreamPropertySocketRemoteHostName`
  `_kCFStreamPropertySocketRemotePortNumber`
  `_kCFStreamPropertySocketSSLContext`
  `_kCFStreamPropertySocketSecurityLevel`, `_kCFStreamSocketSOCKSVersion4`
  `_kCFStreamSocketSOCKSVersion5`
  `_kCFStreamSocketSecurityLevelNegotiatedSSL`
  `_kCFStreamSocketSecurityLevelNone`, `_kCFStreamSocketSecurityLevelSSLv2`
  `_kCFStreamSocketSecurityLevelSSLv3`, `_kCFStreamSocketSecurityLevelTLSv1`
  `_kCFStringBinaryHeapCallBacks`, `_kCFTypeArrayCallBacks`
  `_kCFTypeBagCallBacks`, `_kCFTypeDictionaryKeyCallBacks`
  `_kCFTypeDictionaryValueCallBacks`, `_kCFTypeSetCallBacks`
  `_kCFURLFileDirectoryContents`, `_kCFURLFileExists`
  `_kCFURLFileLastModificationTime`, `_kCFURLFileLength`, `_kCFURLFileOwnerID`
  `_kCFURLFilePOSIXMode`, `_kCFURLHTTPStatusCode`, `_kCFURLHTTPStatusLine`
  `_kCFUseCollectableAllocator`, `_kCFUserNotificationAlertHeaderKey`
  `_kCFUserNotificationAlertMessageKey`, `_kCFUserNotificationAlertSourceKey`
  `_kCFUserNotificationAlertTopMostKey`
  `_kCFUserNotificationAlternateButtonTitleKey`
  `_kCFUserNotificationCheckBoxLabelsKey`
  `_kCFUserNotificationCheckBoxTitlesKey`
  `_kCFUserNotificationDefaultButtonTitleKey`, `_kCFUserNotificationFlagsKey`
  `_kCFUserNotificationIconPathKey`, `_kCFUserNotificationIconURLKey`
  `_kCFUserNotificationKeyboardTypesKey`
  `_kCFUserNotificationLocalizationPathKey`
  `_kCFUserNotificationLocalizationURLKey`
  `_kCFUserNotificationOtherButtonTitleKey`
  `_kCFUserNotificationPopUpSelectionKey`
  `_kCFUserNotificationPopUpTitlesKey`
  `_kCFUserNotificationProgressIndicatorValueKey`
  `_kCFUserNotificationSessionIDKey`, `_kCFUserNotificationSoundPathKey`
  `_kCFUserNotificationSoundURLKey`, `_kCFUserNotificationTextFieldLabelsKey`
  `_kCFUserNotificationTextFieldTitlesKey`
  `_kCFUserNotificationTextFieldValuesKey`, `_kCFUserNotificationTimeoutKey`
  `_kCFUserNotificationTokenKey`, `_kCFXMLTreeErrorDescription`
  `_kCFXMLTreeErrorLineNumber`, `_kCFXMLTreeErrorLocation`
  `_kCFXMLTreeErrorStatusCode`

## Gap

The tree's other sources are not built, so the names they export are absent:

- ICU-dependent sources: `CFLocale.c`, `CFLocaleIdentifier.c`, `CFTimeZone.c`,
  `CFCalendar.c`, `CFDateFormatter.c`, `CFNumberFormatter.c`,
  `CFStringUtilities.c`, `CFICUConverters.c` and `CFBundle_Locale.c` need ICU,
  and no ICU component exists in the tree (ADR-161). Their public families
  (`CFLocale*`, `CFTimeZone*`, `CFCalendar*`, `CFDateFormatter*`,
  `CFNumberFormatter*`, `CFStringConvertIANACharSetNameToEncoding`,
  `CFStringConvertEncodingToIANACharSetName`, `CFBundleCopyLocalizationsForPreferences`,
  `CFBundleCopyPreferredLocalizationsFromArray` and the ICU encoding conversions)
  are missing. The 28 symbols the built sources still reference from those
  files are link gaps under provider `CoreFoundation` in
  `Manifests/known-gaps.toml`: `_CFBundleAllowMixedLocalizations`, `_CFCalendarGetTypeID`, `_CFLocaleCopyCurrent`, `_CFLocaleGetIdentifier`, `_CFLocaleGetTypeID`, `_CFLocaleGetValue`, `_CFNumberFormatterCopyProperty`, `_CFNumberFormatterCreate`, `_CFNumberFormatterCreateStringWithValue`, `_CFNumberFormatterGetFormat`, `_CFNumberFormatterGetLocale`, `_CFNumberFormatterSetFormat`, `_CFNumberFormatterSetProperty`, `_CFStringConvertIANACharSetNameToEncoding`, `_CFTimeZoneGetSecondsFromGMT`, `_CFTimeZoneGetTypeID`, `__CFBundleCopyLanguageSearchListInBundle`, `__CFBundleCopyLanguageSearchListInDirectory`, `__CFCompareStringsWithLocale`, `___CFLocaleGetNullLocale`, `___CFLocaleSetNullLocale`, `___CFStringEncodingCreateICUEncodings`, `___CFStringEncodingGetICUName`, `___CFStringEncodingICUByteLength`, `___CFStringEncodingICUCharLength`, `___CFStringEncodingICUToBytes`, `___CFStringEncodingICUToUnicode`, `___kCFLocaleCollatorID`.
- `CFBridging.c` needs Foundation's `NSCFTypeID.h`, which is not in the tree;
  `CFSetupFoundationBridging` is absent.
- `CFSystemDirectories.c` needs `<sysdir.h>` and the sysdir search-path
  functions, which no component in the tree provides (gap in
  `Docs/spec/libsystem_coreservices.md`); `CFCopySearchPathForDirectoriesInDomains`,
  `__CFStartSearchPathEnumeration` and `__CFGetNextSearchPathEnumeration` are
  absent, and patch 0006 makes `CFError.c` return no localized failure reason
  instead of calling into it.
- Four liblaunch client calls (`_bootstrap_check_in`, `_bootstrap_look_up2`,
  `_bootstrap_register2`, `_bootstrap_strerror`) are known gaps under provider
  `Libc`; `_flsl` is a gap under `libplatform`; and
  `__dispatch_source_set_runloop_timer_4CF` (the alias list alias of
  `_dispatch_source_set_timer`, which ld64.lld does not apply) is a gap under
  `libdispatch`.

The undefined symbols of each built framework are exactly these 34 known gaps
(28 ICU-derived, 4 bootstrap, `_flsl`, and the libdispatch alias); the
component test checks the set on both targets.
