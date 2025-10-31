# Movid GUI 2.0

Modern, ML-focused web interface for Movid pipeline management.

## Features

- **Modern Architecture**: Built with ES6+ modules, no external framework dependencies
- **Beautiful Dark Theme**: VSCode-inspired design with professional aesthetics
- **Category Organization**: Modules organized into Input, Filter, ML, Output, and Utility
- **Interactive Canvas**: Drag-and-drop module creation, visual connection drawing
- **Real-time Preview**: Live image preview from any module output
- **Dynamic Properties**: Auto-generated property forms based on module metadata
- **Zoom & Pan**: Smooth canvas navigation with mouse wheel and drag
- **Pipeline Management**: Save/load pipeline configurations to slots
- **Performance Monitoring**: Real-time FPS display and statistics

## Getting Started

1. Start Movid backend:
   ```bash
   ./movid
   ```

2. Open GUI in browser:
   ```
   http://127.0.0.1:7500/gui/html2/index.html
   ```

## Usage

### Creating Modules
- **Drag & Drop**: Drag modules from left sidebar onto canvas
- **Search**: Use search box to filter modules by name
- **Categories**: Click category buttons to filter by type

### Connecting Modules
1. Click on output port (right side, orange)
2. Drag to input port (left side, teal)
3. Release to create connection

### Editing Properties
1. Select module by clicking on it
2. Edit properties in right panel
3. Click "Apply" or press Enter to save

### Canvas Navigation
- **Pan Mode**: Toggle pan mode, then click-drag to move canvas
- **Zoom**: Mouse wheel or zoom buttons (+/-/Reset)
- **Select Mode**: Default mode for interacting with modules

### Pipeline Control
- **Start/Stop**: Control pipeline execution
- **Auto Layout**: Automatically arrange modules
- **Load/Save**: Manage pipeline presets in slots

### Context Menu
- Right-click on module for quick actions:
  - Delete module
  - Duplicate module

## Keyboard Shortcuts

- `Delete` - Delete selected module (planned)
- `Ctrl+S` - Save pipeline (planned)
- `Ctrl+Z` - Undo last action (planned)

## Architecture

```
gui/html2/
├── index.html         # Main HTML structure
├── css/
│   └── style.css      # Complete styling (dark theme)
└── js/
    ├── app.js         # Main application controller
    ├── api.js         # Backend API wrapper
    ├── canvas.js      # Canvas rendering engine
    ├── ui.js          # UI manager (sidebars, tabs, modals)
    └── properties.js  # Dynamic property editor
```

## Module Categories

- **ML**: Machine learning modules (face detection, tracking, etc.)
- **Input**: Data sources (Image, Camera, Video)
- **Filter**: Image processing (Erode, Dilate, Smooth, Canny, etc.)
- **Output**: Visualization and streaming
- **Utility**: Helper modules (BackgroundSubtract, Amplify)

## API Compatibility

GUI 2.0 uses the same REST API as the original GUI:
- `/factory/list` - List available modules
- `/pipeline/status` - Get pipeline state
- `/pipeline/create`, `/pipeline/remove` - Module lifecycle
- `/pipeline/set` - Update properties
- `/pipeline/connect` - Create connections
- `/pipeline/start`, `/pipeline/stop` - Pipeline control
- `/pipeline/slot/*` - Save/load pipelines
- `/stream?module=X` - Live image streams

## Browser Requirements

- Modern browser with ES6+ module support:
  - Chrome 61+
  - Firefox 60+
  - Safari 11+
  - Edge 79+

## Development

The code uses ES6 modules with no build step required. Simply edit files and refresh browser.

### Adding New Features

1. **New UI Component**: Add to `ui.js`
2. **Canvas Rendering**: Modify `canvas.js`
3. **Property Types**: Extend `properties.js`
4. **API Endpoints**: Add to `api.js`

### Debugging

Open browser DevTools (F12) to see console logs and network requests.

## Known Issues

- File browser for file paths not implemented yet
- Minimap rendering placeholder
- Keyboard shortcuts not yet implemented
- Connection validation could be stricter

## Future Enhancements

- [ ] Undo/redo system
- [ ] Keyboard shortcuts
- [ ] Module templates for common ML workflows
- [ ] Connection type validation
- [ ] Multi-select and group operations
- [ ] Export/import pipeline as JSON
- [ ] Performance profiling per module
- [ ] WebSocket for real-time updates
- [ ] Dark/light theme toggle
- [ ] Module search with fuzzy matching

## Credits

Built for Movid computer vision framework.
Designed specifically for Apple Silicon M3+ with Metal acceleration.
