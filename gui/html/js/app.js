// Movid GUI 2.0 - Main Application
// Modern ES6+ with canvas-based node rendering

import { PipelineCanvas } from './canvas.js';
import { API } from './api.js';
import { UIManager } from './ui.js';
import { PropertyEditor } from './properties.js';

class MovidApp {
    constructor() {
        this.canvas = null;
        this.api = new API();
        this.ui = new UIManager(this);
        this.propertyEditor = new PropertyEditor(this);
        this.modules = [];
        this.selectedModule = null;
        this.isRunning = false;

        this.init();
    }

    async init() {
        console.log('Initializing Movid GUI 2.0...');

        // Initialize canvas
        this.canvas = new PipelineCanvas(document.getElementById('pipeline-canvas'), this);

        // Load available modules from factory
        await this.loadModules();

        // Load pipeline status
        await this.updateStatus();

        // Set up event listeners
        this.setupEventListeners();

        // Start update loop
        this.startUpdateLoop();

        console.log('Movid GUI 2.0 initialized successfully');
    }

    async loadModules() {
        try {
            const data = await this.api.getModuleList();
            this.modules = data.list.map(name => {
                const details = data.details[name];
                return {
                    name,
                    category: this.categorizeModule(name, details),
                    inputs: details?.inputs || [],
                    outputs: details?.outputs || [],
                    description: this.getModuleDescription(name)
                };
            });

            this.ui.populateModuleList(this.modules);
            console.log(`Loaded ${this.modules.length} modules`);
        } catch (error) {
            console.error('Failed to load modules:', error);
            this.ui.showToast('Failed to load modules', 'error');
        }
    }

    categorizeModule(name, details) {
        const nameLower = name.toLowerCase();

        // ML/AI modules
        if (nameLower.includes('ml') || nameLower.includes('face') ||
            nameLower.includes('detect') || nameLower.includes('track') ||
            nameLower.includes('fiducial') || nameLower.includes('blob')) {
            return 'ml';
        }

        // Input modules
        if (nameLower.includes('image') && !nameLower.includes('display') ||
            nameLower.includes('camera') || nameLower.includes('video')) {
            return 'input';
        }

        // Output modules
        if (nameLower.includes('display') || nameLower.includes('record') ||
            nameLower.includes('stream')) {
            return 'output';
        }

        // Filter modules
        if (nameLower.includes('filter') || nameLower.includes('erode') ||
            nameLower.includes('dilate') || nameLower.includes('smooth') ||
            nameLower.includes('threshold') || nameLower.includes('canny') ||
            nameLower.includes('blur') || nameLower.includes('edge')) {
            return 'filter';
        }

        return 'utility';
    }

    getModuleDescription(name) {
        const descriptions = {
            'Image': 'Load static image from file',
            'Camera': 'Capture video from camera',
            'ImageDisplay': 'Display image output',
            'Erode': 'Morphological erosion operation',
            'Dilate': 'Morphological dilation operation',
            'Smooth': 'Apply smoothing filter',
            'Threshold': 'Binary threshold operation',
            'Canny': 'Canny edge detection',
            'BlobTracker': 'Track blobs in image',
            'FiducialTracker': 'Track fiducial markers',
            'BackgroundSubtract': 'Subtract background',
            'Amplify': 'Amplify image values',
            'FingerTipFinder': 'Detect finger tips',
            'PeakFinder': 'Find peaks in image'
        };
        return descriptions[name] || 'Module for image processing';
    }

    async updateStatus() {
        try {
            const status = await this.api.getPipelineStatus();
            // running is an integer: 0 or 1
            this.isRunning = status.status.running === 1;

            // Update UI
            this.ui.updateStatus(this.isRunning);

            // Update canvas with module positions
            this.canvas.updateNodes(status.status.modules);

            // Update statistics
            this.ui.updateStats(status.status);

            // Update preview if a module is selected
            if (this.selectedModule) {
                this.ui.showPreview(this.selectedModule, this.isRunning);
            }

        } catch (error) {
            console.error('Failed to update status:', error);
        }
    }

    setupEventListeners() {
        // Pipeline controls
        document.getElementById('btn-start').addEventListener('click', () => this.startPipeline());
        document.getElementById('btn-stop').addEventListener('click', () => this.stopPipeline());
        document.getElementById('btn-autolayout').addEventListener('click', () => this.autoLayout());
        document.getElementById('btn-load').addEventListener('click', () => this.loadPipeline());
        document.getElementById('btn-save').addEventListener('click', () => this.savePipeline());

        // Zoom controls
        document.getElementById('btn-zoom-in').addEventListener('click', () => this.canvas.zoomIn());
        document.getElementById('btn-zoom-out').addEventListener('click', () => this.canvas.zoomOut());
        document.getElementById('btn-zoom-reset').addEventListener('click', () => this.canvas.resetZoom());

        // Mode controls
        document.getElementById('btn-pan-mode').addEventListener('click', () => {
            this.canvas.setMode('pan');
            this.ui.setCanvasMode('pan');
        });
        document.getElementById('btn-select-mode').addEventListener('click', () => {
            this.canvas.setMode('select');
            this.ui.setCanvasMode('select');
        });

        // Tab switching
        document.querySelectorAll('.tab').forEach(tab => {
            tab.addEventListener('click', () => this.ui.switchTab(tab.dataset.tab));
        });

        // Delete module
        document.getElementById('btn-delete-module').addEventListener('click', () => {
            if (this.selectedModule) {
                this.deleteModule(this.selectedModule);
            }
        });

        // Module search
        document.getElementById('module-search').addEventListener('input', (e) => {
            this.ui.filterModules(e.target.value);
        });

        // Keyboard shortcuts
        document.addEventListener('keydown', (e) => {
            // Delete selected module with Delete or Backspace key
            if ((e.key === 'Delete' || e.key === 'Backspace') && this.selectedModule) {
                // Don't delete if typing in an input field
                if (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA') {
                    return;
                }
                e.preventDefault();
                this.deleteModule(this.selectedModule);
            }
        });

        // Category selection
        document.querySelectorAll('.category-header').forEach(header => {
            header.addEventListener('click', () => {
                const category = header.parentElement.dataset.category;
                this.ui.selectCategory(category);
            });
        });
    }

    async createModule(moduleName, x, y) {
        try {
            const result = await this.api.createModule(moduleName);
            if (result.success) {
                const moduleId = result.message;

                // Set position
                await this.api.setModuleProperties(moduleId, { x, y });

                // Set default properties for modules that need them
                if (moduleName === 'Video') {
                    // Set a default video file to prevent crashes
                    await this.api.setModuleProperties(moduleId, {
                        filename: 'media/blob.avi',
                        loop: 'true'
                    });
                } else if (moduleName === 'Image') {
                    // Set a default image file
                    await this.api.setModuleProperties(moduleId, {
                        filename: 'media/image.jpg'
                    });
                } else if (moduleName === 'Camera') {
                    // Set default camera index
                    await this.api.setModuleProperties(moduleId, {
                        index: '0'
                    });
                }

                await this.updateStatus();
                this.ui.showToast(`Created ${moduleName}`, 'success');
                return moduleId;
            }
        } catch (error) {
            console.error('Failed to create module:', error);
            this.ui.showToast('Failed to create module: ' + error.message, 'error');
        }
        return null;
    }

    async deleteModule(moduleId) {
        try {
            // Warn if pipeline is running
            if (this.isRunning) {
                const confirmed = confirm('The pipeline is running. Deleting modules while running may cause issues. Stop the pipeline first?');
                if (confirmed) {
                    await this.stopPipeline();
                    // Wait a bit for pipeline to stop
                    await new Promise(resolve => setTimeout(resolve, 500));
                } else {
                    return; // User cancelled
                }
            }

            await this.api.deleteModule(moduleId);
            this.selectModule(null);
            await this.updateStatus();
            this.ui.showToast('Module deleted', 'success');
        } catch (error) {
            console.error('Failed to delete module:', error);
            this.ui.showToast('Failed to delete module', 'error');
        }
    }

    async connectModules(outputModule, outputIdx, inputModule, inputIdx) {
        try {
            await this.api.connect(outputModule, outputIdx, inputModule, inputIdx);
            await this.updateStatus();
            this.ui.showToast('Modules connected', 'success');
        } catch (error) {
            console.error('Failed to connect modules:', error);
            this.ui.showToast('Failed to connect modules', 'error');
        }
    }

    selectModule(moduleId) {
        this.selectedModule = moduleId;
        this.canvas.selectNode(moduleId);

        if (moduleId) {
            const node = this.canvas.nodes.find(n => n.id === moduleId);
            if (node) {
                this.propertyEditor.show(node);
                this.ui.showPreview(moduleId, this.isRunning);
            }
        } else {
            this.propertyEditor.hide();
            this.ui.hidePreview();
        }
    }

    async updateModuleProperty(moduleId, propertyName, value) {
        try {
            await this.api.setModuleProperties(moduleId, { [propertyName]: value });
            await this.updateStatus();
        } catch (error) {
            console.error('Failed to update property:', error);
            this.ui.showToast('Failed to update property', 'error');
        }
    }

    async startPipeline() {
        try {
            // Validate modules before starting
            const validation = this.validatePipeline();
            if (!validation.valid) {
                const proceed = confirm(
                    'Warning: Pipeline may have configuration issues:\n\n' +
                    validation.warnings.join('\n') +
                    '\n\nStarting may cause the backend to crash. Continue anyway?'
                );
                if (!proceed) {
                    return;
                }
            }

            await this.api.startPipeline();
            this.isRunning = true;
            this.ui.updateStatus(true);
            this.ui.showToast('Pipeline started', 'success');
        } catch (error) {
            console.error('Failed to start pipeline:', error);
            this.ui.showToast('Failed to start pipeline', 'error');
        }
    }

    validatePipeline() {
        const warnings = [];
        const nodes = this.canvas.nodes;

        for (const node of nodes) {
            // Check Video modules
            if (node.name === 'Video') {
                const filename = node.properties?.filename;
                if (!filename || filename === '') {
                    warnings.push(`• Module ${node.id} (Video): No video file specified`);
                } else if (!filename.includes('/') && !filename.includes('\\')) {
                    warnings.push(`• Module ${node.id} (Video): File path may be incomplete: "${filename}"`);
                }
            }

            // Check Image modules
            if (node.name === 'Image') {
                const filename = node.properties?.filename;
                if (!filename || filename === '') {
                    warnings.push(`• Module ${node.id} (Image): No image file specified`);
                }
            }

            // Check Camera modules
            if (node.name === 'Camera') {
                const index = node.properties?.index;
                if (index === undefined || index === '') {
                    warnings.push(`• Module ${node.id} (Camera): No camera index specified`);
                }
            }
        }

        return {
            valid: warnings.length === 0,
            warnings: warnings
        };
    }

    async stopPipeline() {
        try {
            await this.api.stopPipeline();
            this.isRunning = false;
            this.ui.updateStatus(false);

            // Update preview to hide stream
            if (this.selectedModule) {
                this.ui.showPreview(this.selectedModule, false);
            }

            this.ui.showToast('Pipeline stopped', 'success');

            // Force immediate status update
            await this.updateStatus();
        } catch (error) {
            console.error('Failed to stop pipeline:', error);
            this.ui.showToast('Failed to stop pipeline: ' + error.message, 'error');
        }
    }    autoLayout() {
        this.canvas.autoLayout();
        this.ui.showToast('Layout applied', 'success');
    }

    async loadPipeline() {
        try {
            const slots = await this.api.getSlots();
            this.ui.showLoadDialog(slots);
        } catch (error) {
            console.error('Failed to load slots:', error);
            this.ui.showToast('Failed to load pipeline slots', 'error');
        }
    }

    async savePipeline() {
        try {
            const slots = await this.api.getSlots();
            this.ui.showSaveDialog(slots);
        } catch (error) {
            console.error('Failed to load slots:', error);
            this.ui.showToast('Failed to save pipeline', 'error');
        }
    }

    async loadSlot(slotIdx) {
        try {
            await this.api.loadSlot(slotIdx);
            await this.updateStatus();
            this.ui.showToast(`Loaded pipeline from slot ${slotIdx}`, 'success');
        } catch (error) {
            console.error('Failed to load slot:', error);
            this.ui.showToast('Failed to load pipeline', 'error');
        }
    }

    async saveSlot(slotIdx) {
        try {
            await this.api.saveSlot(slotIdx);
            this.ui.showToast(`Saved pipeline to slot ${slotIdx}`, 'success');
        } catch (error) {
            console.error('Failed to save slot:', error);
            this.ui.showToast('Failed to save pipeline', 'error');
        }
    }

    startUpdateLoop() {
        setInterval(async () => {
            await this.updateStatus();

            if (this.isRunning) {
                const stats = await this.api.getStats();
                this.ui.updateFPS(stats);
            }
        }, 1000);
    }
}

// Initialize app when DOM is ready
if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', () => new MovidApp());
} else {
    new MovidApp();
}
