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
  'src/movid.cpp'
]

#source files for libmovid, core+modules ########################
libmovid_src = [
  'src/moDaemon.cpp',
  'src/moDataGenericContainer.cpp',
  'src/moDataStream.cpp',
  'src/moFactory.cpp',
  'src/moLog.cpp',
  'src/moModule.cpp',
  'src/moOSC.cpp',
  'src/moPipeline.cpp',
  'src/moProperty.cpp',
  'src/moThread.cpp',
  'src/moUtils.cpp',
  'src/modules/moAmplifyModule.cpp',
  'src/modules/moBackgroundSubtractModule.cpp',
  'src/modules/moBinaryMaskModule.cpp',
  'src/modules/moBlobFinderModule.cpp',
  'src/modules/moCalibrationModule.cpp',
  'src/modules/moCameraModule.cpp',
  'src/modules/moCannyModule.cpp',
  'src/modules/moCombineModule.cpp',
  'src/modules/moDilateModule.cpp',
  'src/modules/moDistanceTransformModule.cpp',
  'src/modules/moDumpModule.cpp',
  'src/modules/moErodeModule.cpp',
  'src/modules/moEyeTrackerModule.cpp',
  'src/modules/moEyeTracker2Module.cpp',
  'src/modules/moFaceDetectorModule.cpp',
  'src/modules/moFaceUtils.cpp',
  'src/modules/moFaceTrackerBase.cpp',
  'src/modules/moMultiPersonTrackerModule.cpp',
  'src/modules/moFaceFxBase.cpp',
  'src/modules/moLaserEyesModule.cpp',
  'src/modules/moThermalScanModule.cpp',
  'src/modules/moNeonGazeModule.cpp',
  'src/modules/moFunhouseMirrorModule.cpp',
  'src/modules/moAsciiMirrorModule.cpp',
  'src/modules/moDisguiseModule.cpp',
  'src/modules/moGazeShooterModule.cpp',
  'src/modules/moParticleMirrorModule.cpp',
  'src/modules/moFaceRestoreModule.cpp',
  'src/modules/moFaceMaskModule.cpp',
  'src/modules/moOnnxModel.cpp',
  'src/modules/moFaceSwapModule.cpp',
  'src/modules/moEqualizeHistModule.cpp',
  'src/modules/moFiducialFinderModule.cpp',
  'src/modules/moFingerTipFinderModule.cpp',
  'src/modules/moGreedyBlobTrackerModule.cpp',
  'src/modules/moMunkresBlobTrackerModule.cpp',
  'src/modules/moAbstractBlobTrackerModule.cpp',
  'src/modules/moGrayScaleModule.cpp',
  'src/modules/moHighpassModule.cpp',
  'src/modules/moHsvModule.cpp',
  'src/modules/moHuObjectFinderModule.cpp',
  'src/modules/moImageDisplayModule.cpp',
  'src/modules/moVideoWriterModule.cpp',
  'src/modules/moWindowSize.mm',
  'src/modules/moImageFilterModule.cpp',
  'src/modules/moImageModule.cpp',
  'src/modules/moInvertModule.cpp',
  'src/modules/moJustifyModule.cpp',
  'src/modules/moMaskModule.cpp',
  'src/modules/moMirrorImageModule.cpp',
  'src/modules/moPeakFinderModule.cpp',
  'src/modules/moRoiModule.cpp',
  'src/modules/moSmoothModule.cpp',
  'src/modules/moThresholdModule.cpp',
  'src/modules/moTuioModule.cpp',
  'src/modules/moTuio2Module.cpp',
  'src/modules/moVideoModule.cpp',
  'src/modules/moYCrCbThresholdModule.cpp',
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
  print('Movid requires macOS on Apple Silicon M3 or newer.')
  print('Supported: Mac with M3, M3 Pro, M3 Max, M3 Ultra, M4 or newer')
  Exit(1)

# Check for Apple Silicon (ARM64)
try:
  arch = subprocess.check_output(['uname', '-m']).decode().strip()
  if arch != 'arm64':
    print('Error: Apple Silicon (ARM64) required.')
    print('Intel Macs are not supported.')
    print('Movid requires Apple Silicon M3 or newer.')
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
  FRAMEWORKS = ['Cocoa', 'Metal', 'MetalKit', 'CoreML', 'Accelerate', 'MetalPerformanceShaders'],
  CPPDEFINES = ['MOVID_APPLE_SILICON_ONLY', 'MOVID_M3_PLUS'],
  CCFLAGS = ['-target', 'arm64-apple-macos13'],
  CPPPATH = ['src']  # Add src directory for moOpenCVCompat.h and other headers
)
env.Append(CXXFLAGS = ['-std=c++17'])   # onnxruntime / <filesystem>
# drop unused dylibs (pkg-config opencv5 lists all modules, e.g. viz which breaks on VTK upgrades)
env.Append(LINKFLAGS = ['-Wl,-dead_strip_dylibs'])

if mode == 'debug':
  env.Append(CCFLAGS = ['-ggdb', '-O0'])
else:
  env.Append(CCFLAGS = ['-O3', '-mcpu=apple-m3'])




#################################################################
# Build Rules for libmovid and movid daemon
#################################################################

# Use separate build directory
build_dir = 'build'
env.VariantDir(build_dir, 'src', duplicate=0)
env.VariantDir(build_dir + '/contrib', 'contrib', duplicate=0)

# Update source paths to use build directory
libmovid_build_src = [src.replace('src/', build_dir + '/') for src in libmovid_src]
libmovid_build_src = [src.replace('contrib/', build_dir + '/contrib/') for src in libmovid_build_src]
daemon_build_src = [src.replace('src/', build_dir + '/') for src in daemon_src]

# Build library and program in build directory ONLY
libmovid = env.Library(build_dir + '/libmovid', libmovid_build_src)
movid = env.Program(build_dir + '/movid', daemon_build_src + [libmovid])

# Default target is the movid binary (no installation to root)
Default(movid)
