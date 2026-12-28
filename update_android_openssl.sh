#!/bin/bash
# Gets the OpenSSL libraries that HTTPS needs on Android to android_openssl, as Qt does not come with them. The build
# scripts for Android do it, and it is only needed again when the version here has changed.
set -e
cd "$(dirname "$(readlink -f "$0")")"

# From https://github.com/KDAB/android_openssl
VERSION=b71f1470962019bd89534a2919f5925f93bc5779
[ "$(cat android_openssl/version 2>/dev/null)" = $VERSION ] && exit 0

echo "Getting OpenSSL for Android"
rm -rf android_openssl
for abi in arm64-v8a armeabi-v7a; do
    mkdir -p android_openssl/$abi
    for lib in libcrypto_3.so libssl_3.so; do
        curl -fsSL https://raw.githubusercontent.com/KDAB/android_openssl/$VERSION/ssl_3/$abi/$lib -o android_openssl/$abi/$lib
    done
done
echo $VERSION > android_openssl/version
