// PC: JNI-заглушка; вызовы методов MainActivity (setMouseCapture, vibrate) уходят в платформу PC
#pragma once
#include <cstdarg>
#include <cstdint>
#define JNIEXPORT
#define JNICALL
#define JNI_OK 0
#define JNI_ERR (-1)
typedef int32_t jint; typedef float jfloat; typedef uint8_t jboolean; typedef void* jobject; typedef void* jclass; typedef const char* jmethodID; typedef void* jstring;
void pcCallActivity(const char* method, va_list ap);
struct JNIEnv {
    jclass GetObjectClass(jobject o) { return o ? o : (jobject)1; }
    jmethodID GetMethodID(jclass, const char* name, const char*) { return name; }
    void CallVoidMethod(jobject, jmethodID m, ...) { va_list ap; va_start(ap, m); pcCallActivity(m, ap); va_end(ap); }
    jstring NewStringUTF(const char* s) { return (jstring)s; }
    bool ExceptionCheck() { return false; }
    void ExceptionClear() {}
    void DeleteLocalRef(jobject) {}
};
struct JavaVM {
    jint AttachCurrentThread(JNIEnv** e, void*) { static JNIEnv env; *e = &env; return JNI_OK; }
    jint DetachCurrentThread() { return JNI_OK; }
};
