// Port data types: colors and short labels shared by the canvas and the Info tab.

const KNOWN = {
    'cv::Mat':     { color: '#4ec9b0', label: 'image',   desc: 'OpenCV image (cv::Mat)' },
    'Frame':       { color: '#ff9e64', label: 'gpu frame', desc: 'Video frame in GPU memory (no copy; Metal/VideoToolbox)' },
    'blob':        { color: '#e5c07b', label: 'blobs',   desc: 'List of blobs (x, y, size)' },
    'trackedblob': { color: '#d19a66', label: 'tracked', desc: 'List of blobs with persistent blob_id' },
    'fiducial':    { color: '#c678dd', label: 'fiducial', desc: 'List of fiducial markers (id, x, y, angle)' },
    'face':        { color: '#61afef', label: 'faces',   desc: 'List of tracked faces (id, box, eyes, gaze)' },
    'gaze':        { color: '#ff7eb6', label: 'gaze',    desc: 'Gaze point / angles' },
    'face,gaze':   { color: '#a98bf5', label: 'face/gaze', desc: 'Accepts face data (FaceDetector, MultiPersonTracker) or gaze data (EyeTracker, EyeTracker2)' },
};

// Deterministic fallback color for unknown types
function hashColor(type) {
    let h = 0;
    for (let i = 0; i < type.length; i++) h = (h * 31 + type.charCodeAt(i)) >>> 0;
    return `hsl(${h % 360}, 55%, 62%)`;
}

export function portTypeInfo(type) {
    const t = type || 'unknown';
    if (KNOWN[t]) return { type: t, ...KNOWN[t] };
    return { type: t, color: hashColor(t), label: t.replace(/^cv::/, ''), desc: `Data of type "${t}"` };
}

// Extra hint for image ports, derived from the conventional port names
export function imageHint(port) {
    if (!port || port.type !== 'cv::Mat') return '';
    if (/8$/.test(port.name || '')) return '1ch';
    return '';
}
