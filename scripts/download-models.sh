#!/bin/sh
# Download the models used by the face/eye modules into data/models.
#
#   scripts/download-models.sh             all models
#   scripts/download-models.sh swap gpen   only models whose file name matches
#   scripts/download-models.sh yunet iris  small models only (~3 MB, used by CI)
#   scripts/download-models.sh head pose   head detection + head pose models
#   scripts/download-models.sh upscale     super resolution models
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
FF36=https://github.com/facefusion/facefusion-assets/releases/download/models-3.6.0
HP=https://github.com/PINTO0309/High-Angle_Robust_Fast_Head_Pose_Estimation/releases/download/weights
VM=https://github.com/visomaster/visomaster-assets/releases/download/v0.1.0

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
head_detection_yolov9_t_wholebody34.onnx   8192670   $HP/yolov9_t_wholebody34_0100_1x3x640x640.onnx
head_detection_deimv2_n_wholebody49.onnx   15984571  $HP/deimv2_hgnetv2_n_wholebody49_boxes_only.onnx
head_detection_deimv2_s_wholebody49.onnx   42446950  $HP/deimv2_dinov3_s_wholebody49_boxes_only.onnx
face_landmarks_hrffa_hg0_256.onnx          6880606   $HP/hrffa_hg0_ibug68_Nx3x256x256.onnx
face_mesh_mediapipe_blendshapes.onnx       1862967   $VM/face_blendshapes_Nx146x2.onnx
face_mesh_mediapipe_478.onnx               4955447   $VM/face_landmarks_detector_Nx3x256x256.onnx
face_landmarks_hrffa_vitt_256.onnx         35805656  $HP/hrffa_vitt_ibug68_Nx3x256x256.onnx
head_pose_hfhpe_vitt_128.onnx              22559426  $HP/vitt_distill_128_ypr_unified_v19_r180_lr2e4.tar.gz#vitt_distill_128_ypr_unified_v19_r180_lr2e4/hfhpe_vitt_ypr_kappa_1x3x128x128.onnx
head_pose_hfhpe_hgnetv2_128.onnx           7470269   $HP/hgnetv2_distill_128_ypr_unified_v19_r180_lr2e4.tar.gz#hgnetv2_distill_128_ypr_unified_v19_r180_lr2e4/hfhpe_hgnetv2_ypr_kappa_1x3x128x128.onnx
head_pose_6drepnet360.onnx                 94022523  $HP/sixdrepnet360_1x3x224x224_full.onnx
face_age_fran.onnx                         130785959 $FF36/fran.onnx
face_edit_liveportrait_feature_extractor.onnx 3354251   $FF/live_portrait_feature_extractor.onnx
face_edit_liveportrait_motion_extractor.onnx  112636642 $FF/live_portrait_motion_extractor.onnx
face_edit_liveportrait_generator.onnx         222263347 $FF/live_portrait_generator.onnx
face_edit_liveportrait_stitcher.onnx          193259    $FF/live_portrait_stitcher.onnx
face_edit_liveportrait_eye_retargeter.onnx    581421    $FF/live_portrait_eye_retargeter.onnx
face_edit_liveportrait_lip_retargeter.onnx    151022    $FF/live_portrait_lip_retargeter.onnx
upscale_realesr_general_x4v3.onnx             4871181   $VM/realesr-general-x4v3.onnx
upscale_realesrgan_x4plus.onnx                33606180  $VM/RealESRGAN_x4plus.fp16.onnx
upscale_realesrgan_x2plus.onnx                33619494  $VM/RealESRGAN_x2plus.fp16.onnx
upscale_bsrgan_x4.onnx                        33606180  $VM/BSRGANx4.fp16.onnx
upscale_bsrgan_x2.onnx                        33531571  $VM/BSRGANx2.fp16.onnx
upscale_ultrasharp_x4.onnx                    33606180  $VM/4x-UltraSharp.fp16.onnx
upscale_ultramix_smooth_x4.onnx               33606180  $VM/4x-UltraMix_Smooth.fp16.onnx
upscale_tspan_animeup_x2.onnx                 1951250   https://github.com/Kim2091/Kim2091-Models/releases/download/2x-AnimeUp/2x-AnimeUp_fp32.onnx
upscale_realbasicvsr_x4_t10.onnx              59919205  https://github.com/streamdock-dev/models/releases/download/models-1.0.0/realbasicvsr_x4_t10.onnx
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
    case "$URL" in
    *#*)  # a file inside a .tar.gz release asset: URL#member
        curl -fL --progress-bar -o "$NAME.tar.gz.part" "${URL%%#*}"
        tar -xzOf "$NAME.tar.gz.part" "${URL#*#}" > "$NAME.part"
        rm -f "$NAME.tar.gz.part" ;;
    *)  curl -fL --progress-bar -o "$NAME.part" "$URL" ;;
    esac
    if [ "$SIZE" != 0 ] && [ "$(file_size "$NAME.part")" != "$SIZE" ]; then
        echo "error: $NAME has an unexpected size, kept as $NAME.part" >&2
        exit 1
    fi
    mv "$NAME.part" "$NAME"
done

# FaceEdit: the same models rewritten for CoreML, about 8x faster
NAME=face_edit_liveportrait_generator.onnx
# shellcheck disable=SC2086
if wanted $FILTER && [ -f "$NAME" ] && [ ! -f "${NAME%.onnx}_fast.onnx" ]; then
    if command -v uv >/dev/null && [ -f "$here/optimize-liveportrait.py" ]; then
        uv run "$here/optimize-liveportrait.py" "$dest"
    else
        echo "note: FaceEdit is ~8x faster after: uv run $here/optimize-liveportrait.py $dest (needs uv)"
    fi
fi

# FaceAge: one pass instead of nine, about 10x faster
NAME=face_age_fran.onnx
# shellcheck disable=SC2086
if wanted $FILTER && [ -f "$NAME" ] && { [ ! -f "${NAME%.onnx}_768.onnx" ] || [ ! -f "${NAME%.onnx}_1024.onnx" ]; }; then
    if command -v uv >/dev/null && [ -f "$here/optimize-face-age.py" ]; then
        uv run "$here/optimize-face-age.py" "$dest"
    else
        echo "note: FaceAge is faster after: uv run $here/optimize-face-age.py $dest (needs uv)"
    fi
fi

if [ ! -f face_mask_occluder.onnx ] && wanted $FILTER; then
    echo "note: face_mask_occluder.onnx (FaceMask 'occluder' mode) has no public"
    echo "      download; copy it into data/models by hand."
fi
