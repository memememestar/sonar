plugins {
    java
    application
}

java {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
}

application {
    mainClass.set("com.echopulse.desktop.EchoPulseDesktopApp")
}

dependencies {
    testImplementation(libs.junit)
}

tasks.jar {
    archiveBaseName.set("EchoPulseDesktop")
    archiveVersion.set("")
    manifest {
        attributes["Main-Class"] = "com.echopulse.desktop.EchoPulseDesktopApp"
    }
}
