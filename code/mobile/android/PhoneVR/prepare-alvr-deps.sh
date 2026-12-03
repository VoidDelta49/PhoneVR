rustup target add \
    aarch64-linux-android \
    armv7-linux-androideabi \
    x86_64-linux-android \
    i686-linux-android

# Tools needed by `cargo xtask build-client-lib`. ALVR's own `prepare-deps --platform android`
# also builds cargo-apk and downloads OpenXR loaders, which PhoneVR does not need.
# cargo-ndk 4 changed the meaning of `-p`, which ALVR v20.14 uses for the Android platform level.
cargo install --locked cargo-ndk --version "^3"
cargo install --locked cbindgen

rm -r cardboard

# Download sdk source$
CARB_REPO_NAME="cardboard-master"
rm -r "${CARB_REPO_NAME}"
# curl -sLS "https://github.com/googlevr/cardboard/archive/refs/heads/master.zip" > download.zip
curl -sLS "https://github.com/nift4/cardboard/archive/refs/heads/master.zip" > download.zip
unzip download.zip
rm download.zip

# Build sdk
pushd "${CARB_REPO_NAME}"
./gradlew sdk:assembleRelease -Parm64-v8a
popd

# Prepare files
mkdir cardboard
mv "${CARB_REPO_NAME}/sdk/build/outputs/aar/sdk-release.aar" cardboard/cardboard-sdk.aar
cp "${CARB_REPO_NAME}/sdk/include/cardboard.h" cardboard/cardboard.h
rm -r "${CARB_REPO_NAME}"
