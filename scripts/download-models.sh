#!/bin/sh
# Download the models used by the face/eye modules into data/models.
#
#   scripts/download-models.sh             all models
#   scripts/download-models.sh swap gpen   only models whose file name matches
#   scripts/download-models.sh yunet iris  small models only (~3 MB, used by CI)
#
# Files that already exist with the expected size are skipped.
#
# Target: $MANTLE_MODELS_DIR, else data/models in the source tree, else ~/Library/Application Support/MANTLE/data/models (installed).

set -e
here="$(cd "$(dirname "$0")" && pwd)"
if [ -n "$MANTLE_MODELS_DIR" ]; then
    dest="$MANTLE_MODELS_DIR"
elif [ -d "$here/../data/models" ]; then
    dest="$(cd "$here/../data/models" && pwd)"
else
    dest="${MANTLE_USER_DIR:-$HOME/Library/Application Support/MANTLE}/data/models"
fi
mkdir -p "$dest"
cd "$dest"
echo "Models go to $dest"

HF=https://huggingface.co/ModernoTech/FaceSwap-Models/resolve/main
FF=https://github.com/facefusion/facefusion-assets/releases/download/models-3.0.0
ZOO=https://github.com/opencv/opencv_zoo/raw/main/models
MP=https://storage.googleapis.com/mediapipe-assets

# file  size  url
MODELS="
face_detection_yunet_2023mar.onnx       232589    $ZOO/face_detection_yunet/face_detection_yunet_2023mar.onnx
iris_landmark.tflite                    2640568   $MP/iris_landmark.tflite
face_detection_scrfd_160.onnx           16923583  $HF/optimized-coreml/moderno-detector-coreml-160x160.onnx
face_detection_scrfd_320.onnx           16923583  $HF/optimized-coreml/moderno-detector-coreml-320x320.onnx
face_detection_scrfd_640.onnx           16923583  $HF/optimized-coreml/moderno-detector-coreml-640x640.onnx
face_recognizer_arcface_w600k_r50.onnx  174383860 $HF/recognition/moderno-face-recognizer-arcface-r50.onnx
face_swap_inswapper_128_fp16.onnx       277680638 $HF/moderno-faceswap-core-v1.1-fp16.onnx
face_swap_moderno_core_v1.1.onnx        277685504 $HF/moderno-faceswap-core-v1.1-coreml.onnx
face_restore_gpen256.onnx               75718845  $HF/enhancers/moderno-face-enhancer-gpen256-coreml.onnx
face_restore_gfpgan_v1.4.onnx           0         $FF/gfpgan_1.4.onnx
face_restore_codeformer.onnx            376951650 $FF/codeformer.onnx
"

file_size() { stat -L -f %z "$1" 2>/dev/null || stat -L -c %s "$1"; }

wanted() {
    [ $# -eq 0 ] && return 0
    for p in "$@"; do case "$NAME" in *"$p"*) return 0;; esac; done
    return 1
}

FILTER="$*"
echo "$MODELS" | while read -r NAME SIZE URL; do
    [ -z "$NAME" ] && continue
    # shellcheck disable=SC2086
    wanted $FILTER || continue
    if [ -f "$NAME" ] && { [ "$SIZE" = 0 ] || [ "$(file_size "$NAME")" = "$SIZE" ]; }; then
        echo "ok        $NAME"
        continue
    fi
    echo "download  $NAME"
    curl -fL --progress-bar -o "$NAME.part" "$URL"
    if [ "$SIZE" != 0 ] && [ "$(file_size "$NAME.part")" != "$SIZE" ]; then
        echo "error: $NAME has an unexpected size, kept as $NAME.part" >&2
        exit 1
    fi
    mv "$NAME.part" "$NAME"
done

if [ ! -f face_mask_occluder.onnx ] && wanted $FILTER; then
    echo "note: face_mask_occluder.onnx (FaceMask 'occluder' mode) has no public"
    echo "      download; copy it into data/models by hand."
fi
