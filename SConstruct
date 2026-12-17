#################################################################
# Command line options to controll build
#################################################################
AddOption( '--clean-contrib',
  help='force rebuilding of contrib libraries',
  dest='clean-contrib', action="store_true"
)


#################################################################
# Source files list for each target we are building
#################################################################

#source files for the daemon ####################################
daemon_src = [
  'src/mantle.cpp',
  'src/server/FactoryApi.cpp',
  'src/server/Files.cpp',
  'src/server/PipelineApi.cpp',
  'src/server/Presets.cpp',
  'src/server/PreviewStream.cpp',
  'src/server/Request.cpp',
  'src/server/Server.cpp'
]

#source files for libmantle, core+modules ########################
libmantle_src = [
  'src/Daemon.cpp',
  'src/DataGenericContainer.cpp',
  'src/DataStream.cpp',
  'src/Factory.cpp',
  'src/Log.cpp',
  'src/Module.cpp',
  'src/OSC.cpp',
  'src/Pipeline.cpp',
  'src/Property.cpp',
  'src/Thread.cpp',
  'src/Utils.cpp',
  'src/modules/AmplifyModule.cpp',
  'src/modules/BackgroundSubtractModule.cpp',
  'src/modules/BinaryMaskModule.cpp',
  'src/modules/BlobFinderModule.cpp',
  'src/modules/CalibrationModule.cpp',
  'src/modules/CameraModule.cpp',
  'src/modules/CannyModule.cpp',
  'src/modules/CombineModule.cpp',
  'src/modules/DilateModule.cpp',
  'src/modules/DistanceTransformModule.cpp',
  'src/modules/DumpModule.cpp',
  'src/modules/ErodeModule.cpp',
  'src/modules/EyeTrackerModule.cpp',
  'src/modules/EyeTracker2Module.cpp',
  'src/modules/FaceDetectorModule.cpp',
  'src/modules/FaceUtils.cpp',
  'src/modules/FaceTrackerBase.cpp',
  'src/modules/MultiPersonTrackerModule.cpp',
  'src/modules/FaceFxBase.cpp',
  'src/modules/FaceAnalysisBase.cpp',
  'src/modules/FaceLandmarksModule.cpp',
  'src/modules/HeadPoseModule.cpp',
  'src/modules/LaserEyesModule.cpp',
  'src/modules/ThermalScanModule.cpp',
  'src/modules/NeonGazeModule.cpp',
  'src/modules/FunhouseMirrorModule.cpp',
  'src/modules/AsciiMirrorModule.cpp',
  'src/modules/DisguiseModule.cpp',
  'src/modules/GazeShooterModule.cpp',
  'src/modules/ParticleMirrorModule.cpp',
  'src/modules/FaceRestoreModule.cpp',
  'src/modules/FaceAgeModule.cpp',
  'src/modules/FaceEditModule.cpp',
  'src/modules/SuperResolutionModule.cpp',
  'src/modules/FaceMaskModule.cpp',
  'src/modules/OnnxModel.cpp',
  'src/modules/FaceSwapModule.cpp',
  'src/modules/EqualizeHistModule.cpp',
  'src/modules/FiducialFinderModule.cpp',
  'src/modules/FingerTipFinderModule.cpp',
  'src/modules/GreedyBlobTrackerModule.cpp',
  'src/modules/MunkresBlobTrackerModule.cpp',
  'src/modules/AbstractBlobTrackerModule.cpp',
  'src/modules/GrayScaleModule.cpp',
  'src/modules/HighpassModule.cpp',
  'src/modules/HsvModule.cpp',
  'src/modules/HuObjectFinderModule.cpp',
  'src/modules/ImageDisplayModule.cpp',
  'src/modules/VideoWriterModule.cpp',
  'src/modules/WindowSize.mm',
  'src/modules/VtDecoder.mm',
  'src/modules/VtEncoder.mm',
  'src/modules/VtSuperRes.mm',
  'src/Frame.mm',
  'src/vr/Projection.cpp',
  'src/vr/Probe.cpp',
  'src/vr/VrGpu.mm',
  'src/modules/VRFaceUnwarpModule.cpp',
  'src/modules/VRFaceRewarpModule.cpp',
  'src/modules/ImageFilterModule.cpp',
  'src/modules/ImageModule.cpp',
  'src/modules/InvertModule.cpp',
  'src/modules/InfoOverlayModule.cpp',
  'src/modules/ModelSettings.cpp',
  'src/modules/GpuTransformModule.cpp',
  'src/modules/ProxyCompositeModule.cpp',
  'src/modules/ToneMapModule.cpp',
  'src/modules/ToneMapGpu.mm',
  'src/modules/JustifyModule.cpp',
  'src/modules/MaskModule.cpp',
  'src/modules/MirrorImageModule.cpp',
  'src/modules/PeakFinderModule.cpp',
  'src/modules/RoiModule.cpp',
  'src/modules/SmoothModule.cpp',
  'src/modules/ThresholdModule.cpp',
  'src/modules/TuioModule.cpp',
  'src/modules/Tuio2Module.cpp',
  'src/modules/VideoModule.cpp',
  'src/modules/YCrCbThresholdModule.cpp',
  'contrib/bitmap_munkres/match.c'
]

#################################################################
# Check some arguments in command line
#################################################################
mode = ARGUMENTS.get('mode', 'normal')
if mode not in ('normal', 'debug'):
  print('Invalid mode <%s>, fallback to normal' % mode)
  mode = 'normal'
print('Doing compilation in %s mode' % mode)

#################################################################
# Build contrib and configure env for linking against deps
#################################################################
env = SConscript('contrib/SConscript')

#################################################################
# Platform specific settings for build env and OpenCV flags
# Note: ONLY macOS on Apple Silicon M3+ supported
#################################################################
import sys, os, subprocess

# Ensure Homebrew paths are available
os.environ['PATH'] = '/opt/homebrew/bin:/usr/local/bin:' + os.environ.get('PATH', '')

# Verify supported platform - macOS on Apple Silicon M3+ only
if sys.platform != 'darwin':
  print('Error: Only macOS with Apple Silicon is supported.')
  print('MANTLE requires macOS on Apple Silicon M3 or newer.')
  print('Supported: Mac with M3, M3 Pro, M3 Max, M3 Ultra, M4 or newer')
  Exit(1)

# Check for Apple Silicon (ARM64)
try:
  arch = subprocess.check_output(['uname', '-m']).decode().strip()
  if arch != 'arm64':
    print('Error: Apple Silicon (ARM64) required.')
    print('Intel Macs are not supported.')
    print('MANTLE requires Apple Silicon M3 or newer.')
    Exit(1)
except:
  print('Warning: Could not detect architecture, proceeding anyway...')

# Check macOS version (require macOS 13+ for M3 features)
try:
  sw_vers = subprocess.check_output(['sw_vers', '-productVersion']).decode().strip()
  major_version = int(sw_vers.split('.')[0])
  if major_version < 13:
    print('Error: macOS 13 (Ventura) or later required.')
    print('Your version: macOS %s' % sw_vers)
    Exit(1)
except:
  print('Warning: Could not detect macOS version, proceeding anyway...')

print('Building for Apple Silicon (ARM64) with Metal 3 support')

# Add OpenCV flags and libs (OpenCV 5.x only)
opencv_found = False
for pkg_name in ['opencv5']:
  try:
    # Test if package exists
    ret = subprocess.call(['pkg-config', '--exists', pkg_name],
                         stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL)
    if ret == 0:
      print(f'Found {pkg_name} via pkg-config')
      env.ParseConfig(f'pkg-config --cflags --libs {pkg_name}')
      opencv_found = True
      break
  except:
    continue

if not opencv_found:
  print('Error: OpenCV not found via pkg-config.')
  print('Please install OpenCV 5.x:')
  print('  brew install opencv')
  Exit(1)

# Optional: ONNX Runtime (CoreML execution provider for the ONNX face modules)
if subprocess.call(['pkg-config', '--exists', 'libonnxruntime'],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) == 0:
  print('Found onnxruntime via pkg-config (CoreML backend enabled)')
  env.ParseConfig('pkg-config --cflags --libs libonnxruntime')
  env.Append(CPPDEFINES = ['HAVE_ONNXRUNTIME'])
  # rpath so the daemon finds the dylib without DYLD_LIBRARY_PATH
  ort_libdir = subprocess.check_output(['pkg-config', '--variable=libdir', 'libonnxruntime']).decode().strip()
  env.Append(LINKFLAGS = ['-Wl,-rpath,' + ort_libdir])
else:
  print('onnxruntime not found: ONNX face modules use OpenCV dnn only (brew install onnxruntime)')

# Set the compiler if set in ENV
if os.environ.get('CC'): env.Replace(CC=os.environ['CC'])
if os.environ.get('CXX'): env.Replace(CXX=os.environ['CXX'])

# Add Apple frameworks for Apple Silicon
env.Append(
  FRAMEWORKS = ['Cocoa', 'AVFoundation', 'CoreMedia', 'CoreVideo', 'Metal', 'MetalKit', 'CoreML', 'Accelerate', 'MetalPerformanceShaders', 'VideoToolbox'],
  CPPDEFINES = ['MANTLE_APPLE_SILICON_ONLY', 'MANTLE_M3_PLUS'],
  CCFLAGS = ['-target', 'arm64-apple-macos13'],
  CPPPATH = ['src']  # Add src directory for OpenCVCompat.h and other headers
)
env.Append(CXXFLAGS = ['-std=c++17'])   # onnxruntime / <filesystem>
# drop unused dylibs (pkg-config opencv5 lists all modules, e.g. viz which breaks on VTK upgrades)
env.Append(LINKFLAGS = ['-Wl,-dead_strip_dylibs'])

if mode == 'debug':
  env.Append(CCFLAGS = ['-ggdb', '-O0'])
else:
  # apple-m1 runs on every Apple silicon Mac (release builds);
  # tune for your own machine with e.g. `scons mcpu=apple-m3`
  env.Append(CCFLAGS = ['-O3', '-mcpu=' + ARGUMENTS.get('mcpu', 'apple-m1')])




#################################################################
# Build Rules for libmantle and mantle daemon
#################################################################

# Use separate build directory
build_dir = 'build'
env.VariantDir(build_dir, 'src', duplicate=0)
env.VariantDir(build_dir + '/contrib', 'contrib', duplicate=0)

# Update source paths to use build directory
libmantle_build_src = [src.replace('src/', build_dir + '/') for src in libmantle_src]
libmantle_build_src = [src.replace('contrib/', build_dir + '/contrib/') for src in libmantle_build_src]
daemon_build_src = [src.replace('src/', build_dir + '/') for src in daemon_src]

# Build library and program in build directory ONLY
# compile_commands.json for clang-tidy / editors
env.Tool('compilation_db')
cdb = env.CompilationDatabase(build_dir + '/compile_commands.json')

libmantle = env.Library(build_dir + '/libmantle', libmantle_build_src)
mantle = env.Program(build_dir + '/mantle', daemon_build_src + [libmantle])

# Default target is the mantle binary (no installation to root)
Default(mantle, cdb)

# Unit tests (no daemon, no windows): scons build/mantle-tests, run by ./run.sh test
env.VariantDir(build_dir + '/unit', 'tests/unit', duplicate=0)
unit_src = ['main.cpp', 'gpu_frames.mm', 'test_frame.cpp', 'test_tonemap.cpp', 'test_vr.cpp', 'test_properties.cpp']
env.Program(build_dir + '/mantle-tests', [build_dir + '/unit/' + s for s in unit_src] + [libmantle])
