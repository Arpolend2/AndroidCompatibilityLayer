plugins {
    id("com.android.application")
}

android {
    namespace = "ru.androidcompatibilitylayer.storehelper"
    compileSdk = 36

    defaultConfig {
        applicationId = "ru.androidcompatibilitylayer.storehelper"
        minSdk = 23
        targetSdk = 28
        versionCode = 1
        versionName = "1.0"
    }

    lint {
        // This bundled helper runs on the Android 9 compatibility runtime, not Google Play.
        disable += "ExpiredTargetSdkVersion"
    }
}

dependencies {
    implementation("com.auroraoss:gplayapi:4.0.1")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-core:1.11.0")
}
