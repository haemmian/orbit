// version.h - which CatFace firmware this is.
// Raise ORBIT_FW_BUILD by one for every version you want to hand out over the air:
// the phone app offers an update when its bundled firmware has a higher build.
#pragma once

#define ORBIT_FW_VERSION "1.3"
#define ORBIT_FW_BUILD 4

// The phone app looks for this text inside a .bin before it sends it, so only
// CatFace firmware (not WaterPuck or some other sketch) can go over the air.
// Format: ORBITFW|CatFace|<build>|<version>|
#define ORBIT_FW_STR2(x) #x
#define ORBIT_FW_STR(x) ORBIT_FW_STR2(x)
__attribute__((used)) static const char ORBIT_FW_MARKER[] =
    "ORBITFW|CatFace|" ORBIT_FW_STR(ORBIT_FW_BUILD) "|" ORBIT_FW_VERSION "|";
