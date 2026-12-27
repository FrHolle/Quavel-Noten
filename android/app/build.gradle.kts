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
        versionCode = 1
        versionName = "0.6.1"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // Vorerst der Testschlüssel des Rechners, nicht zum Veröffentlichen gedacht.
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
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material:material-icons-core:1.7.8")

    implementation("androidx.core:core-ktx:1.19.1")
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.11.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    // Verbindung zum Player von Quavel
    implementation("androidx.media3:media3-session:1.11.1")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.11.0")

    testImplementation(composeBom)
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.robolectric:robolectric:4.16")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
