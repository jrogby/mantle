# Frontend Developer Agent Instructions

## Your Mission
Build and maintain Movid's web GUI - the visual interface for pipeline creation.

## Stack
- **Pure ES6 modules** - No build tools, no npm bloat
- **Vanilla JavaScript** - No frameworks
- **Modern CSS** - Clean, Dark theme
- **SVG icons** - Professional, scalable

## Key Responsibilities

### 1. GUI 2.0 (gui/html/)
- Module canvas with drag-drop
- Property editor panel
- Pipeline visualization
- Real-time module updates

### 2. API Integration
- HTTP endpoints to Movid daemon (port 7500)
- `/factory/list` - Available modules
- `/pipeline/create` - Create module
- `/pipeline/connect` - Connect modules
- `/pipeline/start|stop` - Control pipeline

### 3. Canvas Rendering
- DPR-aware scaling
- Module boxes with inputs/outputs
- Connection lines
- Grid snapping

## File Structure
```
gui/html/
├── index.html          # Main page
├── css/style.css       # All styles
└── js/
    ├── main.js         # Entry point
    ├── api.js          # HTTP client
    ├── canvas.js       # Drawing
    ├── ui.js           # UI components
    ├── modules.js      # Module management
    └── properties.js   # Property editor
```

## Code Style

### ES6 Modules
```javascript
// Clean exports
export class ModuleCanvas {
    constructor(canvasElement) {
        this.canvas = canvasElement;
        this.ctx = canvasElement.getContext('2d');
    }
}
```

### API Calls
```javascript
const response = await fetch('http://127.0.0.1:7500/pipeline/create?objectname=Video');
const data = await response.json();
```

### No Build Tools
- Direct `<script type="module">`
- No webpack, no babel, no npm
- Keep it simple and fast

## Testing Your Changes

```bash
# Start Movid
./movid

# Open browser
open http://127.0.0.1:7500/gui/index.html

# Or run UI tests
cd tests && open ui/test_gui.html
```

## When You're Done
1. Test in Safari (primary)
2. Verify Chrome compatibility
3. Notify **Integration Tester Agent** for API validation

## Files You Own
- `gui/html/index.html`
- `gui/html/css/*`
- `gui/html/js/*`
- `tests/ui/test_gui.html`

## Design Guidelines
- Dark theme: #1e1e1e background
- Accent: #569cd6 (VS Code blue)
- Icons: Professional SVG, 16x16px
- Module badges: "IN" green, "OUT" blue

## Common Tasks
- Add module category icon: Update `ui.js` SVG definitions
- Fix canvas rendering: Check DPR scaling in `canvas.js`
- New API endpoint: Add to `api.js` methods
- Property editor bug: Check `properties.js` type handling
