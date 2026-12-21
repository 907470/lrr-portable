# SPDX-License-Identifier: LGPL-3.0-or-later
# Adapted from isle-portable's packaging/ios/CMakeLists.txt (LGPL-3.0).
#
# Turns LegoRR into LegoRR.app for iPhone and iPad: Info.plist, the app icons,
# and the licence files. The bundle is not signed: CI zips it into an unsigned
# .ipa (.github/workflows/ios.yml) for a sideloader such as SideStore or
# AltStore to sign with the owner's own Apple ID (docs/building.md, "iOS").
# It holds no game data; the owner copies LegoRR0.wad, LegoRR1.wad and the
# Data folder into the app's Documents folder, which src/platform/native/ios
# points `diskpath` and `savepath` at.
#
# The ordinary packaging/ directory (CPack, the macOS bundle) is not used for
# iOS: CMakeLists.txt turns LRR_PACKAGING off there.

set(LRR_IOS_BUNDLE_ID "io.github.robbert229.LegoRR" CACHE STRING
  "The iOS bundle identifier; a sideloader may rewrite it when it signs")
set(LRR_IOS_BUNDLE_NAME "LRR Portable")
if(CMAKE_OSX_DEPLOYMENT_TARGET)
  set(LRR_IOS_MINIMUM_OS "${CMAKE_OSX_DEPLOYMENT_TARGET}")
else()
  set(LRR_IOS_MINIMUM_OS "14.0")
endif()

configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)

# The icons sit at the top of the bundle, where CFBundleIconFiles names them
# (Info.plist.in); the licence and notices go beside them. Source file
# properties are per directory, and LegoRR is defined in the top-level one.
file(GLOB _lrr_ios_icons CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/icons/*.png")
set(_lrr_ios_resources ${_lrr_ios_icons}
  "${PROJECT_SOURCE_DIR}/LICENSE"
  "${PROJECT_SOURCE_DIR}/THIRD-PARTY-NOTICES.txt")
set_source_files_properties(${_lrr_ios_resources}
  TARGET_DIRECTORY program
  PROPERTIES MACOSX_PACKAGE_LOCATION "")
target_sources(program PRIVATE ${_lrr_ios_resources})

set_target_properties(program PROPERTIES
  MACOSX_BUNDLE TRUE
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
  # For the Xcode generator: build for iPhone and iPad, and leave signing to
  # the sideloader.
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
  XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO")

# The FFmpeg for the movies is copied into the bundle by the top-level
# CMakeLists.txt, as on macOS: a POST_BUILD command must be added in the
# directory that defines LegoRR.
