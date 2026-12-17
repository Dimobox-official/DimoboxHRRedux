// PC: opendir/readdir поверх FindFirstFile
#pragma once
struct dirent { char d_name[260]; };
struct DIR;
DIR* opendir(const char* path);
dirent* readdir(DIR* d);
int closedir(DIR* d);
