// PC: assets APK — папка assets рядом с exe
#pragma once
#include <cstdio>
#include <cstdint>
struct AAssetManager;
struct AAsset;
enum { AASSET_MODE_UNKNOWN = 0, AASSET_MODE_RANDOM = 1, AASSET_MODE_STREAMING = 2, AASSET_MODE_BUFFER = 3 };
AAsset* AAssetManager_open(AAssetManager* mgr, const char* filename, int mode);
int AAsset_read(AAsset* a, void* buf, size_t count);
long AAsset_getLength(AAsset* a);
void AAsset_close(AAsset* a);
