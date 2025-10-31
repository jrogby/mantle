// UI Manager - Handles all interface updates

export class UIManager {
    constructor(app) {
        this.app = app;
        this.currentTab = 'properties';
        this.setupElements();
    }

    setupElements() {
        // Cache element references
        this.elements = {
            // Sidebars
            moduleList: document.getElementById('module-list'),
            moduleSearch: document.getElementById('module-search'),
            categoryButtons: document.querySelectorAll('.category-btn'),

            // Navigation
            startBtn: document.getElementById('start-btn'),
            stopBtn: document.getElementById('stop-btn'),
            layoutBtn: document.getElementById('layout-btn'),
            loadBtn: document.getElementById('load-btn'),
            saveBtn: document.getElementById('save-btn'),
            statusIndicator: document.getElementById('status-indicator'),
            statusText: document.getElementById('status-text'),
            fpsDisplay: document.getElementById('fps-display'),

            // Canvas controls
            selectModeBtn: document.getElementById('select-mode'),
            panModeBtn: document.getElementById('pan-mode'),
            zoomInBtn: document.getElementById('zoom-in'),
            zoomOutBtn: document.getElementById('zoom-out'),
            zoomResetBtn: document.getElementById('zoom-reset'),
            zoomDisplay: document.getElementById('zoom-display'),

            // Right panel
            tabs: document.querySelectorAll('.tab-btn'),
            tabContents: document.querySelectorAll('.tab-content'),
            propertiesPanel: document.getElementById('properties-panel'),
            previewPanel: document.getElementById('preview-panel'),
            infoPanel: document.getElementById('info-panel'),

            // Context menu
            contextMenu: document.getElementById('context-menu'),
            deleteNodeBtn: document.getElementById('delete-node'),
            duplicateNodeBtn: document.getElementById('duplicate-node'),

            // Modals
            loadDialog: document.getElementById('load-dialog'),
            saveDialog: document.getElementById('save-dialog'),
            slotList: document.getElementById('slot-list'),
            saveNameInput: document.getElementById('save-name'),

            // Toast
            toastContainer: document.getElementById('toast-container')
        };

        this.setupEventListeners();
    }

    setupEventListeners() {
        // Module search
        this.elements.moduleSearch.addEventListener('input', (e) => {
            this.filterModules(e.target.value);
        });

        // Category filters
        this.elements.categoryButtons.forEach(btn => {
            btn.addEventListener('click', () => {
                this.selectCategory(btn.dataset.category);
            });
        });

        // Tabs
        this.elements.tabs.forEach(tab => {
            tab.addEventListener('click', () => {
                this.switchTab(tab.dataset.tab);
            });
        });

        // Canvas mode
        this.elements.selectModeBtn.addEventListener('click', () => {
            this.setCanvasMode('select');
        });

        this.elements.panModeBtn.addEventListener('click', () => {
            this.setCanvasMode('pan');
        });

        // Zoom controls
        this.elements.zoomInBtn.addEventListener('click', () => {
            this.app.canvas.zoomIn();
        });

        this.elements.zoomOutBtn.addEventListener('click', () => {
            this.app.canvas.zoomOut();
        });

        this.elements.zoomResetBtn.addEventListener('click', () => {
            this.app.canvas.resetZoom();
        });

        // Context menu
        document.addEventListener('click', () => {
            this.hideContextMenu();
        });

        this.elements.deleteNodeBtn.addEventListener('click', (e) => {
            e.stopPropagation();
            const nodeId = this.elements.contextMenu.dataset.nodeId;
            if (nodeId) {
                this.app.deleteModule(nodeId);
            }
            this.hideContextMenu();
        });

        this.elements.duplicateNodeBtn.addEventListener('click', (e) => {
            e.stopPropagation();
            const nodeId = this.elements.contextMenu.dataset.nodeId;
            if (nodeId) {
                const node = this.app.canvas.nodes.find(n => n.id === nodeId);
                if (node) {
                    this.app.createModule(node.name, node.x + 50, node.y + 50);
                }
            }
            this.hideContextMenu();
        });

        // Modal close buttons
        document.querySelectorAll('.modal-close, .cancel-btn').forEach(btn => {
            btn.addEventListener('click', () => {
                this.hideLoadDialog();
                this.hideSaveDialog();
            });
        });

        // Load/save
        document.getElementById('load-confirm').addEventListener('click', () => {
            const selected = this.elements.slotList.querySelector('.slot-item.selected');
            if (selected) {
                const slotId = selected.dataset.slotId;
                this.app.loadSlot(slotId);
                this.hideLoadDialog();
            }
        });

        document.getElementById('save-confirm').addEventListener('click', () => {
            const name = this.elements.saveNameInput.value.trim();
            if (name) {
                this.app.saveSlot(name);
                this.hideSaveDialog();
            }
        });
    }

    populateModuleList(modules) {
        const list = this.elements.moduleList;
        list.innerHTML = '';

        const categories = {
            ml: [],
            input: [],
            filter: [],
            output: [],
            utility: []
        };

        // Categorize modules
        modules.forEach(module => {
            const category = module.category || 'utility';
            categories[category].push(module);
        });

        // Create category sections
        Object.entries(categories).forEach(([category, mods]) => {
            if (mods.length === 0) return;

            const categoryDiv = document.createElement('div');
            categoryDiv.className = 'module-category';
            categoryDiv.dataset.category = category;

            const header = document.createElement('div');
            header.className = 'category-header';
            header.innerHTML = `
                <span class="category-icon ${category}"></span>
                <span>${category.charAt(0).toUpperCase() + category.slice(1)}</span>
            `;
            categoryDiv.appendChild(header);

            mods.forEach(module => {
                const item = document.createElement('div');
                item.className = 'module-item';
                item.draggable = true;
                item.dataset.module = module.name;
                item.innerHTML = `
                    <span class="category-icon ${module.category}"></span>
                    <span class="module-name">${module.name}</span>
                `;

                // Drag and drop
                item.addEventListener('dragstart', (e) => {
                    e.dataTransfer.setData('text/plain', module.name);
                    e.dataTransfer.effectAllowed = 'copy';
                });

                categoryDiv.appendChild(item);
            });

            list.appendChild(categoryDiv);
        });
    }

    filterModules(query) {
        const items = this.elements.moduleList.querySelectorAll('.module-item');
        const lowerQuery = query.toLowerCase();

        items.forEach(item => {
            const name = item.dataset.module.toLowerCase();
            const matches = name.includes(lowerQuery);
            item.style.display = matches ? 'flex' : 'none';
        });

        // Hide empty categories
        document.querySelectorAll('.module-category').forEach(cat => {
            const visible = Array.from(cat.querySelectorAll('.module-item'))
                .some(item => item.style.display !== 'none');
            cat.style.display = visible ? 'block' : 'none';
        });
    }

    selectCategory(category) {
        this.elements.categoryButtons.forEach(btn => {
            btn.classList.toggle('active', btn.dataset.category === category);
        });

        if (category === 'all') {
            document.querySelectorAll('.module-category').forEach(cat => {
                cat.style.display = 'block';
            });
        } else {
            document.querySelectorAll('.module-category').forEach(cat => {
                cat.style.display = cat.dataset.category === category ? 'block' : 'none';
            });
        }
    }

    switchTab(tabName) {
        this.currentTab = tabName;

        // Update tab buttons
        this.elements.tabs.forEach(tab => {
            tab.classList.toggle('active', tab.dataset.tab === tabName);
        });

        // Update tab contents
        this.elements.tabContents.forEach(content => {
            content.classList.toggle('active', content.id === `${tabName}-panel`);
        });
    }

    updateStatus(status) {
        const isRunning = status && status.status === 'running';

        this.elements.statusIndicator.className = 'status-indicator ' + (isRunning ? 'running' : 'stopped');
        this.elements.statusText.textContent = isRunning ? 'Running' : 'Stopped';

        this.elements.startBtn.disabled = isRunning;
        this.elements.stopBtn.disabled = !isRunning;
    }

    updateFPS(stats) {
        if (stats && stats.fps !== undefined) {
            this.elements.fpsDisplay.textContent = `${Math.round(stats.fps)} FPS`;
        } else {
            this.elements.fpsDisplay.textContent = '-- FPS';
        }
    }

    updateStats(status) {
        if (!status) return;

        const moduleCount = Object.keys(status.modules || {}).length;
        const connectionCount = this.app.canvas.connections.length;

        this.elements.infoPanel.innerHTML = `
            <div class="info-section">
                <h4>Pipeline Statistics</h4>
                <div class="info-row">
                    <span class="info-label">Status:</span>
                    <span class="info-value">${status.status || 'unknown'}</span>
                </div>
                <div class="info-row">
                    <span class="info-label">Modules:</span>
                    <span class="info-value">${moduleCount}</span>
                </div>
                <div class="info-row">
                    <span class="info-label">Connections:</span>
                    <span class="info-value">${connectionCount}</span>
                </div>
            </div>
        `;
    }

    setCanvasMode(mode) {
        this.elements.selectModeBtn.classList.toggle('active', mode === 'select');
        this.elements.panModeBtn.classList.toggle('active', mode === 'pan');
        this.app.canvas.setMode(mode);
    }

    updateZoomDisplay(percent) {
        this.elements.zoomDisplay.textContent = `${percent}%`;
    }

    showContextMenu(x, y, node) {
        this.elements.contextMenu.style.left = x + 'px';
        this.elements.contextMenu.style.top = y + 'px';
        this.elements.contextMenu.style.display = 'block';
        this.elements.contextMenu.dataset.nodeId = node.id;
    }

    hideContextMenu() {
        this.elements.contextMenu.style.display = 'none';
    }

    async showLoadDialog() {
        try {
            const slots = await this.app.api.getSlots();
            const list = this.elements.slotList;
            list.innerHTML = '';

            if (slots.length === 0) {
                list.innerHTML = '<div class="slot-item">No saved pipelines</div>';
            } else {
                slots.forEach(slot => {
                    const item = document.createElement('div');
                    item.className = 'slot-item';
                    item.dataset.slotId = slot.id;
                    item.textContent = slot.name;
                    item.addEventListener('click', () => {
                        list.querySelectorAll('.slot-item').forEach(i => i.classList.remove('selected'));
                        item.classList.add('selected');
                    });
                    list.appendChild(item);
                });
            }

            this.elements.loadDialog.style.display = 'flex';
        } catch (error) {
            this.showToast('Failed to load slot list', 'error');
        }
    }

    hideLoadDialog() {
        this.elements.loadDialog.style.display = 'none';
    }

    showSaveDialog() {
        this.elements.saveNameInput.value = '';
        this.elements.saveDialog.style.display = 'flex';
        this.elements.saveNameInput.focus();
    }

    hideSaveDialog() {
        this.elements.saveDialog.style.display = 'none';
    }

    showToast(message, type = 'info') {
        const toast = document.createElement('div');
        toast.className = `toast toast-${type}`;
        toast.textContent = message;

        this.elements.toastContainer.appendChild(toast);

        // Trigger animation
        setTimeout(() => toast.classList.add('show'), 10);

        // Remove after 3 seconds
        setTimeout(() => {
            toast.classList.remove('show');
            setTimeout(() => toast.remove(), 300);
        }, 3000);
    }

    updatePreview(moduleId) {
        const img = this.elements.previewPanel.querySelector('img');
        if (!img) {
            const newImg = document.createElement('img');
            newImg.style.maxWidth = '100%';
            newImg.style.height = 'auto';
            this.elements.previewPanel.appendChild(newImg);
        }

        const image = this.elements.previewPanel.querySelector('img');
        if (moduleId) {
            image.src = this.app.api.getStreamURL(moduleId, 1.0) + '&t=' + Date.now();
            image.style.display = 'block';
        } else {
            image.style.display = 'none';
        }
    }
}
