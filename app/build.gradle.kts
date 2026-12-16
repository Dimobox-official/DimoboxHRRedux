plugins { id("com.android.application") }

android {
    namespace = "com.dimobox.hrmobile"
    compileSdk = 34
    ndkVersion = "26.1.10909125"
    defaultConfig {
        applicationId = "com.dimobox.hrmobile.beta"
        minSdk = 26
        targetSdk = 34
        versionCode = 40
        versionName = "beta39.1"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake { cppFlags += "-std=c++17"; arguments += "-DANDROID_STL=c++_static" } }
    }
    buildTypes {
        getByName("debug") { isJniDebuggable = false }
        getByName("release") { isMinifyEnabled = false; signingConfig = signingConfigs.getByName("debug") }
    }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
}
