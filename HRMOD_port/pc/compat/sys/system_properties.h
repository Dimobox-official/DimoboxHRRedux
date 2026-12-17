// PC: свойства debug.hr.* — из переменных окружения (debug.hr.rain -> DEBUG_HR_RAIN)
#pragma once
#define PROP_VALUE_MAX 92
int __system_property_get(const char* name, char* value);
