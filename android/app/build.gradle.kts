plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "quavel.noten"
    compileSdk = 37

    defaultConfig {
        applicationId = "quavel.noten"
        // Wie die Quavel-App
        minSdk = 30
        targetSdk = 37
        versionCode = 5
        versionName = "0.6.2"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // Zunächst der Testschlüssel, die fertige APK wird danach mit dem eigenen Schlüssel neu signiert.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
        aidl = true
        buildConfig = true
    }

    androidResources { localeFilters += listOf("de") }

    testOptions { unitTests.isIncludeAndroidResources = true }

    packaging { resources.excludes += setOf("META-INF/LICENSE*", "META-INF/NOTICE*") }

    // Keine Angaben zu den Abhängigkeiten in das Paket schreiben.
    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2026.09.00")
    implementation(composeBom)
    // Bewusst nur die Oberfläche von AndroidX, keine Google-Dienste. Alles andere kann Android selbst.
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.13.0")

    testImplementation(composeBom)
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.16")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
