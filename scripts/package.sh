#!/bin/sh
# Build a relocatable release tree and tarball:
#
#   dist/mantle-<version>-macos-arm64/
#     bin/mantle                      the daemon
#     bin/mantle-download-models      fetches the ONNX face models (to the user dir)
#     share/mantle/gui/html           browser GUI
#     share/mantle/presets            built-in presets
#     share/mantle/data               cascades and small bundled models
#     share/mantle/media              sample media used by presets
#     LICENSE AUTHORS README.md
#
# The binary finds share/mantle relative to itself. Runtime libraries
# (OpenCV, libevent, cJSON, liblo, onnxruntime) come from Homebrew.
#
#   scripts/package.sh [version]

set -e
cd "$(dirname "$0")/.."
version="${1:-$(git describe --tags --always 2>/dev/null || echo dev)}"
name="mantle-${version}-macos-arm64"
out="dist/$name"

[ -x build/mantle ] || scons
rm -rf "$out"
mkdir -p "$out/bin" "$out/share/mantle/gui" "$out/share/mantle/data/models"

cp build/mantle "$out/bin/"
cp scripts/download-models.sh "$out/bin/mantle-download-models"
cp scripts/optimize-liveportrait.py scripts/optimize-face-age.py "$out/bin/"  # run by it
cp -R gui/html "$out/share/mantle/gui/"
mkdir -p "$out/share/mantle/presets"
cp presets/*.txt "$out/share/mantle/presets/"
cp -R data/haarcascades "$out/share/mantle/data/"
# only committed models (large ONNX files are downloaded by the user)
# small models are bundled (fetch first: scripts/download-models.sh yunet iris)
cp -L data/models/LICENSE-* data/models/face_detection_yunet_2023mar.onnx data/models/iris_landmark.tflite \
  "$out/share/mantle/data/models/"
mkdir -p "$out/share/mantle/media"
git ls-files media | while read -r f; do cp "$f" "$out/share/mantle/media/"; done
cp LICENSE AUTHORS README.md "$out/"

tar -C dist -czf "dist/$name.tar.gz" "$name"
echo "dist/$name.tar.gz"
