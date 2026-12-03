<br/><br/>
[![PhonveVR](./.github/LogoPVR.png)](https://github.com/PhoneVR-Developers/PhoneVR/releases)<br/>
![LogoPVRv0 3](https://github.com/PhoneVR-Developers/PhoneVR/assets/4137788/b32a23f6-4264-45f9-99cc-bbdd593a8e94)

<br/>

<img src="./.github/rep1.png" width="50%"><img src="./.github/rep2.jpg" width="50%">
<sup>Pictures used for representational purposes</sup>

[![Build status](https://github.com/PhoneVR-Developers/PhoneVR/actions/workflows/build.yml/badge.svg)](https://github.com/PhoneVR-Developers/PhoneVR/actions)
![GitHub release (latest by date including pre-releases)](https://img.shields.io/github/v/release/PhoneVR-Developers/PhoneVR?color=orange&include_prereleases)
[![Discord](https://img.shields.io/discord/745688786410930296?label=Discuss&logo=Discord&logoColor=white)](https://discord.gg/pNYtBNk)

Use Steam VR-enabled applications with your phone as VR HMD (*Head-mounted display*). The only Open-Source solution to similar commercial packages like VRidge, Riftcat, Trinus etc etc. *Common-network* can be any type of network between desktop and android app, even **USB Tethering** and **Mobile Hotspots** are supported.
<br/>

| Tabs | Links |
| --- | --- |
| Roadmap/Plan/Future Todo | [**Project Kanban**](https://github.com/orgs/PhoneVR-Developers/projects/1/views/1) | 
| Latest Release | [`Github Release`](https://github.com/PhoneVR-Developers/PhoneVR/releases/latest) |
| Previous Builds | [`Github Actions`](https://github.com/PhoneVR-Developers/PhoneVR/actions) |
| Issues | [`Github Issue Tracker`](https://github.com/PhoneVR-Developers/PhoneVR/issues) |
| Discuss/Chat/Help/Real-Time Updates/Any - Discord | [`Discord Server Invite Link`](https://discord.com/invite/pNYtBNk) |

## Contents
* [Requirements](#requirements)
* [Installation](#installation)
* [Advanced Configuration](#advanced-configuration)
* [Development](#development)
* [AI-Assisted Development](#ai-assisted-development)
* [Troubleshooting](#troubleshooting)
* [Issue / Bug Reporting](#issue--bug-reporting)

## Requirements

A PC with SteamVR and the [ALVR streamer](https://github.com/alvr-org/ALVR#install) installed (Windows 10 or above, or Linux), and a smartphone with *Android 8.0 (Oreo) or above* and *OpenGL-ES 3.0 or above*, plus a Cardboard-compatible viewer.

## Installation
PhoneVR(PVR) is an ALVR client for phones: the PC side runs the [ALVR](https://github.com/alvr-org/ALVR) streamer (OpenVR API), and the phone side uses the Google Cardboard API.

> **Note:** The legacy PhoneVR server (Windows SteamVR driver) and the Google VR (GVR) based app variant have been removed from this fork. Use the ALVR streamer instead; it offers hardware encoding, a GUI and an installer, and much lower latency.

### Desktop (ALVR Streamer)
* Currently only **[ALVR v20.14.1](https://github.com/alvr-org/ALVR/releases/tag/v20.14.1)** (latest stable) is supported by this build of PhoneVR. The phone app and the streamer versions must match.
  * Older version
    - Upstream PhoneVR (`master`) and earlier builds of this fork -> ALVR v20.8.0
    - PhoneVR v1.4.0-beta -> ALVR v20.7.1
    - PhoneVR v1.3.0-beta -> ALVR v20.6.1
    - PhoneVR v1.2.0-beta -> ALVR v20.5.0
    - PhoneVR v1.1.0-beta -> ALVR v20.2.1
    - PhoneVR v1.0.0-beta -> ALVR v20.1.0
* Use the install guide of ALVR Server from [here](https://github.com/alvr-org/ALVR#install).

### Phone
* Install the Android Apk on your mobile from [`Releases`](https://github.com/PhoneVR-Developers/PhoneVR/releases/latest) page.
* Make sure that "Run in Background", "Auto Start"(Restart on Crash) permissions, if exists on your device(especially Xiaomi users), are given. Also make sure that any kind of 3rd party battery saver app dosen't kill PhoneVR when in background.
* Open the app and tap **Start ALVR**. On first start you will be asked to scan the QR code of your Cardboard viewer.

## Advanced Configuration
* ALVR settings are documented [here](https://github.com/alvr-org/ALVR/wiki/Settings-guide) and [here](https://github.com/alvr-org/ALVR/wiki/Settings-tutorial).

## Development
This Project is presently under testing. But, pull requests are welcome. 

* Android App: App folder: `<root>/code/mobile/android/PhoneVR`
  * Run `prepare-alvr-deps.sh` once before building; it builds the ALVR client library and the Cardboard SDK.
  * For testing, this project has 2 Build Configs, Debug and Release. Debug has lots of debugging callouts to logcat from both JAVA and JNI.
  * PhoneVR is Android AVD compatible.
    * ALVR Server networking
      * Similar to ALVR-Over-USB (https://github.com/alvr-org/ALVR/wiki/ALVR-wired-setup-(ALVR-over-USB))
      * Once `ALVR Streamer (PC) Configuration` is done from the above link. Then you should, in terminal/cmd, execute
        * `adb forward tcp:9943 tcp:9943`
        * `adb forward tcp:9944 tcp:9944`

* External Vendor Libraries used:
  * Json (https://github.com/nlohmann/json) (code/common/libs/json)
  * Google Cardboard SDK (https://github.com/googlevr/cardboard), built from a fork by `prepare-alvr-deps.sh`
  * ACRA v5.7 (https://github.com/ACRA/acra)
  * ALVR (https://github.com/alvr-org/ALVR) (code/mobile/android/PhoneVR/ALVR)

* Code styling
  * Repo enforces clang-format v16.0.0 (.clang-format) for C/C++ and spotless (.editorconfig, google-java-format, ktfmt) for Java/Kotlin files
  * To autofix clang-format'ing issues devs can use `make format`
  * To autofix spotless format issues devs can goto PhoneVR android project folder and use `./gradlew spotlessApply` or use [spotless-gradle](https://plugins.jetbrains.com/plugin/18321-spotless-gradle) plugin for AndroidStudio/IDEs

## AI-Assisted Development
Changes to this fork are being made with the help of [Claude Code](https://claude.com/claude-code), Anthropic's AI coding assistant. Work so far and planned:
* ✅ Security and privacy fixes (crash reporting, analytics, unneeded permissions)
* ✅ Bug fixes in the ALVR native client
* ✅ Removal of legacy/deprecated code (Google VR SDK app variant, legacy Windows PhoneVR server)
* Gradle, dependency and CI workflow updates

Every AI-assisted change is reviewed by a maintainer before it is merged. Commits made with Claude's help carry a `Co-Authored-By: Claude` trailer, so you can tell them apart in the git history.

## Troubleshooting
* Android App doesn't connect to the ALVR streamer
  1. Make sure that both the PC and Android devices are in the same Local Network. (connected to the same router/wifi device)
  2. Follow the [ALVR troubleshooting guide](https://github.com/alvr-org/ALVR/wiki/Troubleshooting) (firewall, ports, etc.).

* Android App automatically comes back to the start page after some VR Application usage
  - Check if `Android System Battery saver` or similar applications are killing the app when in background. Usually can be found is `Android Setting` -> `Application Manager` or `Application Settings` according to your Android device flavour/OEM.

* Lag while using VR App on mobile
  - Make sure you are not using debug variant of APK(unless you really want to).
  - Check the statistics in the ALVR streamer dashboard to find the bottleneck.

* Incase above mentioned things have not been helpful to you, then you might want to **Install Debug variant of APK** from the [`Github Actions`](https://github.com/PhoneVR-Developers/PhoneVR/actions) build artifacts, which can help you/us to get more detailed logs.

## Issue / Bug Reporting

Prior to reporting your Issue/Bug, please check out the ongoing issues ([here](https://github.com/PhoneVR-Developers/PhoneVR/issues) and [here](https://github.com/alvr-org/ALVR/issues)), If you have the same issue, you can join and watch that discussion(s).

You can use the [`Github Issues`](https://github.com/PhoneVR-Developers/PhoneVR/issues) to submit PhoneVR related issues/bugs related to working of this Project or for any query.
For reporting ALVRServer related issues please use [`ALVR Github Issues`](https://github.com/alvr-org/ALVR/issues).

For quick resolution you may want to add the following data along with your issue/bug report,

<ins>For Installation-time or SteamVR-and-PhoneVR-linking issues,</ins>
* `steamvr.vrsettings` file in default location `C:\Program Files (x86)\Steam\config\steamvr.vrsettings`
* `vrserver.txt` file in default location `C:\Program Files (x86)\Steam\logs\vrserver.txt`
* Open a `cmd` in the follow default directory and copy paste output of the `vrcmd` command. `C:\Program Files (x86)\Steam\steamapps\common\SteamVR\bin\win64\vrcmd.exe`

<ins>For networking issues,</ins>

* Network Capture of Desktop `.pcap` file. How-to-get-it-> [Here](https://github.com/PhoneVR-Developers/PhoneVR/issues/26#issuecomment-683905486)
* Network Capture of Android/Mobile `.pcap` file. How-to-get-it-> [Here](https://github.com/PhoneVR-Developers/PhoneVR/issues/26#issuecomment-687640757)

<ins>If Unexpected android app crashes occur(unexpected means, you did **NOT** get</ins> [this](https://user-images.githubusercontent.com/4137788/102040730-9c168180-3df3-11eb-985a-5d8d6798ea5a.jpg) <ins>screen when PhoneVR crashed),</ins>

1. Open `PhoneVR` android app and let it crash.
2. Collect `bugreport-xxx.zip` from android device (How-to under *"Capture a bug report from a device"* paragraph [here](https://developer.android.com/studio/debug/bug-report#bugreportdevice))
3. Attach the `bugreport-xxx.zip` file in Discord or GitHub or mail to *"phonevr.crash@gmail.com"*

<ins>**Common files required for all kinds issues,**</ins>
* ALVR logs from its server, are available in the GUI (you may which to enable Setting -> Logging -> [Log to disk](https://github.com/alvr-org/ALVR/wiki/Settings-guide#log-to-disk) if you want to keep saving the logs to file, even after alvr is closed 
* Screenshots / Videos are much more helpful for developers to understand the issues faster.
* And ofcourse, how to reproduce the issue :)
