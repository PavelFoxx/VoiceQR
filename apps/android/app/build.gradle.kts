plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}
android {
    namespace = "dev.voiceqr.player"
    compileSdk = 35
    ndkVersion = providers.gradleProperty("voiceqr.ndk").getOrElse("28.2.13676358")
    providers.gradleProperty("voiceqr.buildTools").orNull?.let { buildToolsVersion = it }
    defaultConfig {
        applicationId = "dev.voiceqr.player"
        val parallelInstall = providers.gradleProperty("voiceqr.parallelInstall").orNull == "true"
        if (parallelInstall) applicationIdSuffix = ".parallel"
        manifestPlaceholders["playerLabel"] = if (parallelInstall) "VoiceQR Player 1.7.2" else "VoiceQR Player"
        minSdk = 26
        targetSdk = 35
        versionCode = 10
        versionName = "1.7.2"
        ndk { abiFilters += listOf("arm64-v8a", "x86_64") }
        externalNativeBuild {
            cmake { arguments += listOf("-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=Release", "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON") }
        }
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }
    externalNativeBuild {
        cmake {
            path = file("../../../CMakeLists.txt")
            version = "3.22.1"
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures { compose = true }
    packaging { resources.merges += listOf("META-INF/LICENSE*", "META-INF/NOTICE*") }
}
dependencies {
    implementation(platform("androidx.compose:compose-bom:2025.04.01"))
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material:material-icons-core")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.8.7")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.8.7")
    for (name in listOf("core", "camera2", "lifecycle", "view"))
        implementation("androidx.camera:camera-$name:1.4.2")
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}
