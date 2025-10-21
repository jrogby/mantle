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
  # 'src/modules/moCalibrationModule.cpp',  # TODO: Migrate Delaunay triangulation to cv::Subdiv2D
  'src/modules/moCameraModule.cpp',
  'src/modules/moCannyModule.cpp',
  'src/modules/moCombineModule.cpp',
  'src/modules/moDilateModule.cpp',
  'src/modules/moDistanceTransformModule.cpp',
  'src/modules/moDumpModule.cpp',
  'src/modules/moErodeModule.cpp',
  'src/modules/moEqualizeHistModule.cpp',
  # 'src/modules/moFiducialFinderModule.cpp',  # TODO: Uses libfidtrack with IplImage*
  # 'src/modules/moFingerTipFinderModule.cpp',  # TODO: Uses CvSeq for contours
  'src/modules/moGreedyBlobTrackerModule.cpp',
  'src/modules/moMunkresBlobTrackerModule.cpp',
  'src/modules/moAbstractBlobTrackerModule.cpp',
  'src/modules/moGrayScaleModule.cpp',
  'src/modules/moHighpassModule.cpp',
  'src/modules/moHsvModule.cpp',
  # 'src/modules/moHuObjectFinderModule.cpp',  # TODO: Uses CvSeq for shape matching
  'src/modules/moImageDisplayModule.cpp',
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

# Add OpenCV flags and libs (try opencv4 first, then opencv)
opencv_found = False
for pkg_name in ['opencv4', 'opencv']:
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
  print('Please install OpenCV 4.x:')
  print('  brew install opencv')
  Exit(1)

# Set the compiler if set in ENV
if os.environ.get('CC'): env.Replace(CC=os.environ['CC'])
if os.environ.get('CXX'): env.Replace(CXX=os.environ['CXX'])

# Add Apple frameworks for Apple Silicon
env.Append(
  FRAMEWORKS = ['Metal', 'MetalKit', 'CoreML', 'Accelerate', 'MetalPerformanceShaders'],
  CPPDEFINES = ['MOVID_APPLE_SILICON_ONLY', 'MOVID_M3_PLUS'],
  CCFLAGS = ['-target', 'arm64-apple-macos13'],
  CPPPATH = ['src']  # Add src directory for moOpenCVCompat.h and other headers
)

if mode == 'debug':
  env.Append(CCFLAGS = ['-ggdb', '-O0'])
else:
  env.Append(CCFLAGS = ['-O3', '-mcpu=apple-m3'])




#################################################################
# Build Rules for libmovid and movid daemon
#################################################################
libmovid = env.Library('libmovid', libmovid_src )
env.Program('movid', daemon_src + [libmovid])
