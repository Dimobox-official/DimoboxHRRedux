#pragma once
#define PRIO_PROCESS 0
int gettid();
int setpriority(int which, int who, int prio);
