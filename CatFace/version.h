// version.h - which CatFace firmware this is.
// ORBIT_FW_VERSION is what people see: general.features.fixes, e.g. 1.6.0 (a new
// feature version), 1.6.1 (small additions and bug fixes on top of it), 2.0.0.
// ORBIT_FW_BUILD is internal and never shown: raise it by one for EVERY version
// you hand out. The phone app offers an update when its bundled firmware has a
// higher build, and GitHub releases are named v<ORBIT_FW_VERSION>.
#pragma once

#define ORBIT_FW_VERSION "1.6.0"
#define ORBIT_FW_BUILD 9

// The phone app looks for this text inside a .bin before it sends it, so only
// CatFace firmware (not WaterPuck or some other sketch) can go over the air.
// Format: ORBITFW|CatFace|<build>|<version>|
#define ORBIT_FW_STR2(x) #x
#define ORBIT_FW_STR(x) ORBIT_FW_STR2(x)
__attribute__((used)) static const char ORBIT_FW_MARKER[] =
    "ORBITFW|CatFace|" ORBIT_FW_STR(ORBIT_FW_BUILD) "|" ORBIT_FW_VERSION "|";
