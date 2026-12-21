// MANTLE GUI 2.0 - Main Application
// Modern ES6+ with canvas-based node rendering

import { PipelineCanvas, isBypassed } from './canvas.js';
import { API } from './api.js';
import { UIManager } from './ui.js';
import { PropertyEditor } from './properties.js';
import { MODULE_GROUPS, MODULE_SUMMARIES } from './modulegroups.js';
import { TransportBar } from './transport.js';
import { DisplaysArea } from './displays.js';

class MantleApp {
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
        console.log('Initializing MANTLE GUI 2.0...');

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

        // play/step/seek/in-out bar for video files
        this.transport = new TransportBar(this);
        this.displays = new DisplaysArea(this);

        console.log('MANTLE GUI 2.0 initialized successfully');
    }

    async loadModules() {
        try {
            const data = await this.api.getModuleList();
            this.modules = data.list.map(name => {
                const details = data.details[name];
                return {
                    name,
                    category: this.categorizeModule(name, details),
                    group: this.groupModule(name, details),
                    task: details?.category || 'utility',
                    engine: details?.engine || 'cpu',
                    tags: details?.tags || [],
                    inputs: details?.inputs || [],
                    outputs: details?.outputs || [],
                    description: this.getModuleDescription(name, details)
                };
            });

            this.ui.populateModuleList(this.modules);
            console.log(`Loaded ${this.modules.length} modules`);
        } catch (error) {
            console.error('Failed to load modules:', error);
            this.ui.showToast('Failed to load modules', 'error');
        }
    }

    // Fine-grained sidebar groups, in display order. Modules not listed fall
    // back to a group derived from their coarse type.
    groupModule(name, details) {
        for (const [group, names] of MODULE_GROUPS) {
            if (names.includes(name)) return group;
        }
        return { input: 'Input', output: 'Output', filter: 'Other filters', ml: 'Other detection' }[this.categorizeModule(name, details)] || 'Other';
    }

    // Coarse node colour/icon from the module's task category (server: MODULE_CLASSIFY)
    categorizeModule(name, details) {
        return { source: 'input', filter: 'filter', detection: 'ml', tracking: 'ml', 'face-fx': 'ml', output: 'output' }[details?.category] || 'utility';
    }

    // Short sidebar line; the full text is the server's module description
    getModuleDescription(name, details) {
        const short = MODULE_SUMMARIES[name];
        if (short) return short;
        const full = (details?.description || '').trim();
        if (!full) return 'Image processing module';
        const first = full.match(/^.*?[.!?](\s|$)/);
        return (first ? first[0] : full).trim();
    }

    async updateStatus(epoch) {
        try {
            const status = await this.api.getPipelineStatus();
            // a start/stop happened while this request was in flight: its answer is stale
            if (epoch !== undefined && epoch !== (this.stateEpoch || 0)) return;
            // running is an integer: 0 or 1
            this.isRunning = status.status.running === 1;
            this.isPaused = status.status.paused === 1;
            this.ui.updateStatus(this.isRunning, this.isPaused);

            // Update canvas with module positions
            this.canvas.updateNodes(status.status.modules);

            // Update statistics
            this.ui.updateStats(status.status);

            // ImageDisplay modules shown in the browser
            this.displays?.update(status.status.modules, this.isRunning);

            // Update preview if a module is selected
            if (this.selectedModule) {
                this.ui.showPreview(this.selectedModule, this.isRunning);
            }

        } catch (error) {
            console.error('Failed to update status:', error);
            this.isRunning = false;
            this.stats = {};
            this.ui.updateStatus('offline');
        }
    }

    setupEventListeners() {
        // Pipeline controls
        // buttons don't keep the focus: Space stays the pipeline / transport key
        for (const id of ['btn-run', 'btn-stop']) {
            const b = document.getElementById(id);
            b.addEventListener('mousedown', (e) => e.preventDefault());
        }
        document.getElementById('btn-run').addEventListener('click', () => this.runPipeline());
        document.getElementById('btn-stop').addEventListener('click', () => this.stopPipeline());
        document.getElementById('btn-autolayout').addEventListener('click', () => this.autoLayout());
        document.getElementById('btn-load').addEventListener('click', () => this.loadPipeline());
        document.getElementById('btn-presets').addEventListener('click', () => this.ui.showPresetDialog());
        document.getElementById('btn-save').addEventListener('click', () => this.savePipeline());

        // Zoom controls
        document.getElementById('btn-zoom-in').addEventListener('click', () => this.canvas.zoomIn());
        document.getElementById('btn-zoom-out').addEventListener('click', () => this.canvas.zoomOut());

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
            // Don't interfere with typing in form fields
            if (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA' || e.target.tagName === 'SELECT') {
                return;
            }
            if (e.key === ' ' && e.target.tagName !== 'BUTTON' && !e.metaKey && !e.ctrlKey && !e.altKey) {
                if (this.transport?.visible()) {
                    e.preventDefault();
                    this.transport.playPause();   // also starts, and replays after the end
                    return;
                }
                e.preventDefault();
                this.runPipeline();   // start / pause / resume, like the button
                return;
            }
            if (this.transport?.handleKey(e)) return;
            if (e.key === 'Escape') {
                this.canvas.cancelInteraction();
                return;
            }
            if ((e.key === 'b' || e.key === 'B') && !e.metaKey && !e.ctrlKey && !e.altKey && this.selectedModule) {
                e.preventDefault();
                this.toggleBypass(this.selectedModule);
                return;
            }
            if (e.key !== 'Delete' && e.key !== 'Backspace') return;

            // A selected connection takes priority over a selected module
            const conn = this.canvas.selectedConnection;
            if (conn) {
                e.preventDefault();
                this.canvas.selectedConnection = null;
                this.disconnectInput(conn.to, conn.toIdx);
            } else if (this.selectedModule) {
                e.preventDefault();
                this.deleteModule(this.selectedModule);
            }
        });

        // Dropping a file outside a file field must not make the browser open it
        window.addEventListener('dragover', (e) => {
            if (e.dataTransfer?.types?.includes('Files')) e.preventDefault();
        });
        window.addEventListener('drop', (e) => {
            if (e.dataTransfer?.types?.includes('Files')) e.preventDefault();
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
                        filename: 'media/target-1080p.mp4',
                        loop: 'true'
                    });
                } else if (moduleName === 'Image') {
                    // Set a default image file that exists
                    await this.api.setModuleProperties(moduleId, {
                        filename: 'media/fidtest1.jpg'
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

    async disconnectInput(inputModule, inputIdx, { quiet = false } = {}) {
        try {
            await this.api.disconnect(inputModule, inputIdx);
            await this.updateStatus();
            if (!quiet) this.ui.showToast('Disconnected', 'success');
        } catch (error) {
            console.error('Failed to disconnect:', error);
            this.ui.showToast('Failed to disconnect', 'error');
            await this.updateStatus();
        }
    }

    // Move a wire: connect the new input, then clear the old one
    async rerouteConnection(conn, newInputModule, newInputIdx) {
        try {
            await this.api.connect(conn.from, conn.fromIdx, newInputModule, newInputIdx);
            if (conn.to !== newInputModule || conn.toIdx !== newInputIdx) {
                await this.api.disconnect(conn.to, conn.toIdx);
            }
            await this.updateStatus();
            this.ui.showToast('Connection moved', 'success');
        } catch (error) {
            console.error('Failed to move connection:', error);
            this.ui.showToast('Failed to move connection', 'error');
            await this.updateStatus();
        }
    }

    // Remove every wire into or out of a module
    async disconnectAll(moduleId) {
        const conns = this.canvas.connections.filter(c => c.from === moduleId || c.to === moduleId);
        if (conns.length === 0) {
            this.ui.showToast('Module has no connections', 'info');
            return;
        }
        try {
            for (const c of conns) await this.api.disconnect(c.to, c.toIdx);
            this.ui.showToast(`Removed ${conns.length} connection${conns.length > 1 ? 's' : ''}`, 'success');
        } catch (error) {
            console.error('Failed to disconnect all:', error);
            this.ui.showToast('Failed to disconnect', 'error');
        }
        await this.updateStatus();
    }

    selectModule(moduleId) {
        this.selectedModule = moduleId;
        this.canvas.selectNode(moduleId);
        if (this.ui.lastStatus) this.ui.updateStats(this.ui.lastStatus);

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

    // Save many node positions, then refresh once (avoids nodes jumping back
    // to stale server positions while a layout is being saved)
    async saveNodePositions(nodes) {
        try {
            await Promise.all(nodes.flatMap(n => [
                this.api.setModuleProperties(n.id, { x: n.x }),
                this.api.setModuleProperties(n.id, { y: n.y }),
            ]));
        } catch (error) {
            console.error('Failed to save layout:', error);
            this.ui.showToast('Failed to save layout', 'error');
        }
        await this.updateStatus();
    }

    // Bypass: the module passes its input image through unchanged
    async toggleBypass(moduleId) {
        const node = this.canvas.nodes.find(n => n.id === moduleId);
        if (!node || !(node.inputs || []).length) return;
        const on = !isBypassed(node);
        await this.updateModuleProperty(moduleId, 'bypass', on);
        this.ui.showToast(`${moduleId}: ${on ? 'bypassed' : 'enabled'}`, 'info');
        if (this.selectedModule === moduleId) this.selectModule(moduleId);   // refresh the property panel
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

    // one toast per new module error (the node keeps showing it)
    toastNewErrors(stats) {
        this.shownErrors = this.shownErrors || {};
        for (const [id, s] of Object.entries(stats)) {
            if (s.error && this.shownErrors[id] !== s.error) this.ui.showToast(`${id}: ${s.error}`, 'error');
            this.shownErrors[id] = s.error || null;
        }
    }

    // One pipeline command at a time: clicks while one runs are ignored, status
    // polls that started before it are dropped (stateEpoch), and afterwards the
    // state comes from the server, not from what the GUI expected.
    async pipelineCommand(fn) {
        if (this.pipelineBusy) return;
        this.pipelineBusy = true;
        this.stateEpoch = (this.stateEpoch || 0) + 1;
        this.ui.updateStatus(this.isRunning, this.isPaused);
        try {
            await fn();
        } finally {
            this.stateEpoch++;
            this.pipelineBusy = false;
            await this.updateStatus(this.stateEpoch);
        }
    }

    // the Start / Pause / Resume button
    runPipeline() {
        if (!this.isRunning) return this.startPipeline();
        return this.setPaused(!this.isPaused);
    }

    // explicit on / off: a toggle sent twice (double click, stale state) undid itself
    setPaused(on) {
        return this.pipelineCommand(async () => {
            try {
                const res = await this.api.pausePipeline(on ? 'on' : 'off');
                this.isPaused = res.message === 'paused';
            } catch (error) {
                console.error('Failed to pause pipeline:', error);
                this.ui.showToast('Failed to pause pipeline', 'error');
            }
        });
    }

    togglePause() { return this.setPaused(!this.isPaused); }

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

            await this.pipelineCommand(async () => {
                this.ui.updateStatus('starting');
                await this.api.startPipeline();
                this.isRunning = true;
                this.isPaused = false;
                this.ui.showToast('Pipeline started', 'success');
            });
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
        await this.pipelineCommand(async () => {
            try {
                await this.api.stopPipeline();
                this.isRunning = false;
                this.isPaused = false;
                this.stats = {};
                this.ui.updateFPS(this.stats);
                if (this.selectedModule) this.ui.showPreview(this.selectedModule, false);   // hide the stream
                this.ui.showToast('Pipeline stopped', 'success');
            } catch (error) {
                console.error('Failed to stop pipeline:', error);
                this.ui.showToast('Failed to stop pipeline: ' + error.message, 'error');
            }
        });
    }

    autoLayout() {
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

    async loadPreset(name, title, source = null) {
        try {
            const wasRunning = this.isRunning;
            if (wasRunning) await this.api.stopPipeline?.();
            await this.api.loadPreset(name, source);
            await this.updateStatus();
            this.canvas.autoLayout?.();
            this.ui.showToast(`Loaded preset "${title || name}" - press Start to run`, 'success');
        } catch (error) {
            console.error('Failed to load preset:', error);
            this.ui.showToast('Failed to load preset: ' + error.message, 'error');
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
        // Sequential loop (never overlapping requests): a slow server can't deliver
        // replies out of order and flip the Running/Stopped indicator back and forth.
        const tick = async () => {
            const epoch = this.stateEpoch || 0;
            try {
                const [, res] = await Promise.all([
                    this.updateStatus(epoch),
                    this.api.getStats().catch(() => null)
                ]);
                if (epoch === (this.stateEpoch || 0)) {
                    this.stats = (this.isRunning && res?.stats) ? res.stats : {};
                    this.toastNewErrors(this.stats);
                    this.ui.updateFPS(this.stats);
                    if (this.ui.lastStatus) this.ui.updateStats(this.ui.lastStatus);
                }
            } finally {
                this.updateTimer = setTimeout(tick, 1000);
            }
        };
        tick();
    }
}

// Initialize app when DOM is ready
if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', () => { window.mantleApp = new MantleApp(); });
} else {
    window.mantleApp = new MantleApp();   // handy from the devtools console
}
