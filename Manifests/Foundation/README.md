<!-- SPDX-License-Identifier: BSD-2-Clause -->
<!-- Copyright (c) 2026 The ravynOS Authors -->

# Foundation

Collections, strings, dates, notifications and the geometry types, as a dylib
with the install name
`/System/Library/Frameworks/Foundation.framework/Foundation`. Wave 2
(DESIGN.md 7): Objective-C against the objc4 ABI, starting from the adopted
Cocotron tree rather than from a blank file.

- [upstream/](upstream/) is pristine Cocotron Foundation. It is pinned in
  VENDORS and never edited here; see [_PROVENANCE](_PROVENANCE).
- [LICENSE.txt](LICENSE.txt) is that tree's MIT licence, as adopted.
- [manifest.toml](manifest.toml) lists no sources and exports nothing yet, so
  `rv build` produces no Foundation product until the rewrite.

The C prototype that preceded this component (geometry, ranges, a partial
NSString) is archived at
[Docs/design/archive/c-prototype/Foundation-src/](../../Docs/design/archive/c-prototype/Foundation-src/).
Its NSGeometry test went with it. Read the pinned tree for the behaviour Wave 2
keeps; read Apple's macOS 26 headers for the interface it must match
(DESIGN.md 6).
