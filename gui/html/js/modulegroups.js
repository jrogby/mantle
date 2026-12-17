// Fine-grained module groups for the sidebar, in display order.
// A module not listed here is grouped by its coarse type (app.js groupModule).

export const MODULE_GROUPS = [
    ['Input', ['Camera', 'Video', 'Image']],
    ['Color & tone', ['GrayScale', 'Hsv', 'Invert', 'EqualizeHist', 'Amplify']],
    ['Blur & edges', ['Smooth', 'Highpass', 'Canny']],
    ['Morphology', ['Erode', 'Dilate', 'DistanceTransform']],
    ['Threshold & masks', ['Threshold', 'YCrCbThreshold', 'BinaryMask', 'Mask', 'BackgroundSubtract']],
    ['Geometry & combine', ['MirrorImage', 'Roi', 'Combine']],
    ['GPU (Metal)', ['GpuTransform', 'ProxyComposite', 'ToneMap']],
    ['Blobs & markers', ['BlobFinder', 'BlobTrackerGreedy', 'BlobTrackerMunkres', 'BlobJustify', 'BlobCalibration', 'FiducialFinder', 'FingerTipFinder', 'PeakFinder', 'HuObjectFinder']],
    ['Face & eye tracking', ['FaceDetector', 'FaceLandmarks', 'HeadPose', 'EyeTracker', 'EyeTracker2', 'MultiPersonTracker']],
    ['Face AI (ONNX)', ['FaceMask', 'FaceRestore', 'FaceSwap', 'FaceAge', 'FaceEdit']],
    ['Upscaling', ['SuperResolution']],
    ['VR', ['VRFaceUnwarp', 'VRFaceRewarp']],
    ['Fun effects', ['AsciiMirror', 'Disguise', 'FunhouseMirror', 'GazeShooter', 'LaserEyes', 'NeonGaze', 'ParticleMirror', 'ThermalScan']],
    ['Output', ['ImageDisplay', 'VideoWriter', 'InfoOverlay', 'Dump']],
    ['Network (TUIO)', ['Tuio', 'Tuio2']],
];

// One-line sidebar summaries (the Info tab shows the full description).
export const MODULE_SUMMARIES = {
    // Input
    Camera: 'Live frames from a webcam or camera',
    Video: 'Plays a video file as the source, optionally looping',
    Image: 'Repeats a still image as the source',
    // Color & tone
    GrayScale: 'Converts color to 8-bit grayscale',
    Hsv: 'Keeps pixels within an HSV color range (binary mask)',
    Invert: 'Inverts brightness: dark becomes bright',
    InfoOverlay: 'Draws a label + running modules, models, engines on the image',
    GpuTransform: 'Crop, rotate, flip, resize on the GPU (no copies)',
    ToneMap: 'HDR to SDR: exposure, auto exposure, tone curves, looks (GPU)',
    ProxyComposite: 'Puts a processed proxy back into the full-res frame',
    EqualizeHist: 'Boosts contrast by equalizing the histogram',
    Amplify: 'Multiplies pixel values to brighten the image',
    // Blur & edges
    Smooth: 'Removes noise with median, gaussian or box blur',
    Highpass: 'Keeps fine detail, removes slow gradients',
    Canny: 'Finds edges (white lines on black)',
    // Morphology
    Erode: 'Shrinks white regions, removes small specks',
    Dilate: 'Grows white regions, fills small holes',
    DistanceTransform: 'Distance of each white pixel to the nearest black one',
    // Threshold & masks
    Threshold: 'Grayscale to black/white at a fixed or adaptive level',
    YCrCbThreshold: 'Keeps pixels within a YCrCb range, e.g. skin tones',
    BinaryMask: 'Blacks out the image wherever a second mask image is black',
    Mask: 'Blacks out the image using a mask image file',
    BackgroundSubtract: 'Removes a stored background so only changes remain',
    // Geometry & combine
    MirrorImage: 'Flips the image horizontally, vertically or both',
    Roi: 'Crops to a rectangular region of interest',
    Combine: 'Overlays a second image on top of the first',
    // Blobs & markers
    BlobFinder: 'Finds white regions and outputs them as blobs',
    BlobTrackerGreedy: 'Gives blobs stable IDs by nearest-neighbour matching',
    BlobTrackerMunkres: 'Gives blobs stable IDs by optimal (Hungarian) matching',
    BlobJustify: 'Shifts, scales or rotates blob positions',
    BlobCalibration: 'Maps blob positions from camera to screen coordinates',
    FiducialFinder: 'Detects reacTIVision fiducial markers: id, position, angle',
    FingerTipFinder: 'Finds a hand\'s fingertips and palm center',
    PeakFinder: 'Finds and boxes the brightest spots',
    HuObjectFinder: 'Recognizes registered shapes by contour (Hu moments)',
    // Face & eye tracking
    FaceDetector: 'Fast CNN face detection (YuNet / SCRFD) with landmarks',
    EyeTracker: 'Eyes, irises and gaze direction of one person',
    EyeTracker2: 'Precise iris and eyelid landmarks with gaze (v2)',
    MultiPersonTracker: 'Tracks several people with IDs, irises and gaze',
    // Face AI (ONNX)
    FaceMask: 'Per-face masks that keep hands, hair and glasses in front',
    FaceRestore: 'Sharpens and restores faces (GFPGAN, CodeFormer, GPEN)',
    FaceAge: 'Makes faces older or younger (FRAN)',
    FaceEdit: 'Changes expressions and head rotation (LivePortrait)',
    SuperResolution: 'Upscales video (Apple VideoToolbox, Real-ESRGAN, BSRGAN, TSPAN, RealBasicVSR)',
    FaceSwap: 'Swaps faces to an identity from an image or live source',
    // VR
    VRFaceUnwarp: 'Straight face views from VR video (both eyes) for the face modules; detects the lens',
    FaceLandmarks: '68 face points (HRFFA), robust to profile; fills in points for heads',
    HeadPose: 'Head yaw/pitch/roll and a weight that fades effects at hard angles',
    VRFaceRewarp: 'Puts the processed VR face views back into the full frame (GPU)',
    // Fun effects
    AsciiMirror: 'Live ASCII art / Matrix glyph rain of the camera',
    Disguise: 'Drawn-on hats, glasses and masks that follow your head',
    FunhouseMirror: 'Funhouse warps on your face: big head, swirl, ripple',
    GazeShooter: 'Game: shoot drifting rocks with laser eyes by looking',
    LaserEyes: 'Laser beams from the eyes in the direction you look',
    NeonGaze: 'Paint glowing neon trails with your gaze',
    ParticleMirror: 'Your image as thousands of particles that react to you',
    ThermalScan: 'Sci-fi thermal camera with face lock-on',
    // Output
    ImageDisplay: 'Shows the image in a desktop window',
    VideoWriter: 'Records to a video file (hardware H.264 / HEVC / ProRes)',
    Dump: 'Logs incoming data to the console for debugging',
    // Network
    Tuio: 'Sends blobs and markers as TUIO 1.1 over OSC/UDP',
    Tuio2: 'Sends blobs and markers as TUIO 2.0 over OSC/UDP',
};
