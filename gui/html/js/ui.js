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
            categoryHeaders: document.querySelectorAll('.category-header'),

            // Navigation
            startBtn: document.getElementById('btn-start'),
            stopBtn: document.getElementById('btn-stop'),
            layoutBtn: document.getElementById('btn-autolayout'),
            loadBtn: document.getElementById('btn-load'),
            saveBtn: document.getElementById('btn-save'),
            statusIndicator: document.getElementById('status-indicator'),
            statusText: document.getElementById('status-text'),
            fpsDisplay: document.getElementById('fps-display'),

            // Canvas controls
            selectModeBtn: document.getElementById('btn-select-mode'),
            panModeBtn: document.getElementById('btn-pan-mode'),
            zoomInBtn: document.getElementById('btn-zoom-in'),
            zoomOutBtn: document.getElementById('btn-zoom-out'),
            zoomResetBtn: document.getElementById('btn-zoom-reset'),
            zoomDisplay: document.getElementById('zoom-level'),

                        // Right panel
            tabs: document.querySelectorAll('.tab'),
            tabContents: document.querySelectorAll('.tab-content'),
            propertiesPanel: document.getElementById('properties-content'),
            previewPanel: document.getElementById('tab-preview'),
            infoPanel: document.getElementById('tab-info'),

            // Context menu (may not exist)
            contextMenu: document.getElementById('context-menu'),
            deleteNodeBtn: document.getElementById('delete-node'),
            duplicateNodeBtn: document.getElementById('duplicate-node'),

            // Modals (may not exist)
            modal: document.getElementById('modal'),
            modalTitle: document.getElementById('modal-title'),
            modalBody: document.getElementById('modal-body'),
            modalConfirm: document.getElementById('modal-confirm'),
            modalCancel: document.getElementById('modal-cancel'),
            modalClose: document.querySelector('.modal-close'),
            loadDialog: document.getElementById('load-dialog'),
            saveDialog: document.getElementById('save-dialog'),
            slotList: document.getElementById('slot-list'),
            saveNameInput: document.getElementById('save-name'),

            // Preview
            previewImage: document.getElementById('preview-image'),
            previewEmpty: document.getElementById('preview-empty'),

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

        // Category filters (click on category headers)
        this.elements.categoryHeaders.forEach(header => {
            header.addEventListener('click', () => {
                const category = header.parentElement.dataset.category;
                this.selectCategory(category);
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

        // Context menu (only if elements exist)
        if (this.elements.contextMenu) {
            document.addEventListener('click', () => {
                this.hideContextMenu();
            });

            // Handle all context menu actions
            this.elements.contextMenu.addEventListener('click', (e) => {
                const item = e.target.closest('.context-menu-item');
                if (!item) return;

                e.stopPropagation();
                const action = item.dataset.action;
                const nodeId = this.elements.contextMenu.dataset.nodeId;

                if (action === 'delete' && nodeId) {
                    this.app.deleteModule(nodeId);
                } else if (action === 'duplicate' && nodeId) {
                    const node = this.app.canvas.nodes.find(n => n.id === nodeId);
                    if (node) {
                        this.app.createModule(node.name, node.x + 50, node.y + 50);
                    }
                } else if (action === 'preview' && nodeId) {
                    // Switch to preview tab and show preview
                    this.switchTab('preview');
                    this.app.selectModule(nodeId);
                }

                this.hideContextMenu();
            });
        }

        // Legacy support for direct button IDs (can be removed if not used)
        if (this.elements.deleteNodeBtn) {
            this.elements.deleteNodeBtn.addEventListener('click', (e) => {
                e.stopPropagation();
                const nodeId = this.elements.contextMenu?.dataset.nodeId;
                if (nodeId) {
                    this.app.deleteModule(nodeId);
                }
                this.hideContextMenu();
            });
        }

        if (this.elements.duplicateNodeBtn) {
            this.elements.duplicateNodeBtn.addEventListener('click', (e) => {
                e.stopPropagation();
                const nodeId = this.elements.contextMenu?.dataset.nodeId;
                if (nodeId) {
                    const node = this.app.canvas.nodes.find(n => n.id === nodeId);
                    if (node) {
                        this.app.createModule(node.name, node.x + 50, node.y + 50);
                    }
                }
                this.hideContextMenu();
            });
        }

        // Modal close buttons (only if they exist)
        const modalCloseButtons = document.querySelectorAll('.modal-close, .cancel-btn');
        if (modalCloseButtons.length > 0) {
            modalCloseButtons.forEach(btn => {
                btn.addEventListener('click', () => {
                    this.hideLoadDialog();
                    this.hideSaveDialog();
                });
            });
        }

        // Load/save (only if elements exist)
        const loadConfirm = document.getElementById('load-confirm');
        if (loadConfirm) {
            loadConfirm.addEventListener('click', () => {
                const selected = this.elements.slotList?.querySelector('.slot-item.selected');
                if (selected) {
                    const slotId = selected.dataset.slotId;
                    this.app.loadSlot(slotId);
                    this.hideLoadDialog();
                }
            });
        }

        const saveConfirm = document.getElementById('save-confirm');
        if (saveConfirm) {
            saveConfirm.addEventListener('click', () => {
                const name = this.elements.saveNameInput?.value.trim();
                if (name) {
                    this.app.saveSlot(name);
                    this.hideSaveDialog();
                }
            });
        }
    }

    populateModuleList(modules) {
        const list = this.elements.moduleList;
        list.innerHTML = '';

        // Count modules per category
        const counts = {
            all: modules.length,
            ml: 0,
            input: 0,
            filter: 0,
            output: 0,
            utility: 0
        };

        // Create module items
        modules.forEach(module => {
            const category = module.category || 'utility';
            counts[category]++;

            const item = document.createElement('div');
            item.className = 'module-item';
            item.draggable = true;
            item.dataset.module = module.name;
            item.dataset.category = category;

            // Get category icon (SVG icons)
            const icons = {
                input: '<svg width="16" height="16" viewBox="0 0 16 16" fill="none"><rect width="16" height="16" rx="3" fill="currentColor" opacity="0.15"/><text x="8" y="11" font-family="monospace" font-size="7" font-weight="bold" fill="currentColor" text-anchor="middle">IN</text></svg>',
                filter: '<svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor"><path d="M6 10.5a.5.5 0 0 1 .5-.5h3a.5.5 0 0 1 0 1h-3a.5.5 0 0 1-.5-.5zm-2-3a.5.5 0 0 1 .5-.5h7a.5.5 0 0 1 0 1h-7a.5.5 0 0 1-.5-.5zm-2-3a.5.5 0 0 1 .5-.5h11a.5.5 0 0 1 0 1h-11a.5.5 0 0 1-.5-.5z"/></svg>',
                ml: '<svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor"><path d="M8 0a8 8 0 1 0 0 16A8 8 0 0 0 8 0zM4.5 7.5a.5.5 0 0 0 0 1h5.793l-2.147 2.146a.5.5 0 0 0 .708.708l3-3a.5.5 0 0 0 0-.708l-3-3a.5.5 0 1 0-.708.708L10.293 7.5H4.5z"/></svg>',
                output: '<svg width="16" height="16" viewBox="0 0 16 16" fill="none"><rect width="16" height="16" rx="3" fill="currentColor" opacity="0.15"/><text x="8" y="11" font-family="monospace" font-size="6" font-weight="bold" fill="currentColor" text-anchor="middle">OUT</text></svg>',
                utility: '<svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor"><path d="M8 4.754a3.246 3.246 0 1 0 0 6.492 3.246 3.246 0 0 0 0-6.492zM5.754 8a2.246 2.246 0 1 1 4.492 0 2.246 2.246 0 0 1-4.492 0z"/><path d="M9.796 1.343c-.527-1.79-3.065-1.79-3.592 0l-.094.319a.873.873 0 0 1-1.255.52l-.292-.16c-1.64-.892-3.433.902-2.54 2.541l.159.292a.873.873 0 0 1-.52 1.255l-.319.094c-1.79.527-1.79 3.065 0 3.592l.319.094a.873.873 0 0 1 .52 1.255l-.16.292c-.892 1.64.901 3.434 2.541 2.54l.292-.159a.873.873 0 0 1 1.255.52l.094.319c.527 1.79 3.065 1.79 3.592 0l.094-.319a.873.873 0 0 1 1.255-.52l.292.16c1.64.893 3.434-.902 2.54-2.541l-.159-.292a.873.873 0 0 1 .52-1.255l.319-.094c1.79-.527 1.79-3.065 0-3.592l-.319-.094a.873.873 0 0 1-.52-1.255l.16-.292c.893-1.64-.902-3.433-2.541-2.54l-.292.159a.873.873 0 0 1-1.255-.52l-.094-.319z"/></svg>'
            };

            item.innerHTML = `
                <div class="module-item-header">
                    <div class="module-item-icon ${category}">${icons[category] || '<svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor"><path d="M0 2a2 2 0 0 1 2-2h12a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H2a2 2 0 0 1-2-2V2zm4.5 5.5a.5.5 0 0 0 0 1h5.793l-2.147 2.146a.5.5 0 0 0 .708.708l3-3a.5.5 0 0 0 0-.708l-3-3a.5.5 0 1 0-.708.708L10.293 7.5H4.5z"/></svg>'}</div>
                    <div class="module-item-name">${module.name}</div>
                </div>
                ${module.description ? `<div class="module-item-description">${module.description}</div>` : ''}
            `;

            // Drag and drop
            item.addEventListener('dragstart', (e) => {
                e.dataTransfer.setData('text/plain', module.name);
                e.dataTransfer.effectAllowed = 'copy';
            });

            list.appendChild(item);
        });

        // Update category counts
        Object.entries(counts).forEach(([category, count]) => {
            const countEl = document.getElementById(`count-${category}`);
            if (countEl) {
                countEl.textContent = count;
            }
        });
    }

    filterModules(query) {
        const items = this.elements.moduleList.querySelectorAll('.module-item');
        const lowerQuery = query.toLowerCase();

        items.forEach(item => {
            const name = item.dataset.module.toLowerCase();
            const matches = name.includes(lowerQuery);
            item.style.display = matches ? 'block' : 'none';
        });
    }

    selectCategory(category) {
        // Update active state on category headers
        this.elements.categoryHeaders.forEach(header => {
            const headerCategory = header.parentElement.dataset.category;
            header.classList.toggle('active', headerCategory === category);
        });

        // Filter module items
        const items = this.elements.moduleList.querySelectorAll('.module-item');
        if (category === 'all') {
            items.forEach(item => {
                item.style.display = 'block';
            });
        } else {
            items.forEach(item => {
                const itemCategory = item.dataset.category;
                item.style.display = itemCategory === category ? 'block' : 'none';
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

        if (this.elements.statusIndicator) {
            this.elements.statusIndicator.className = 'status-indicator ' + (isRunning ? 'running' : 'stopped');
        }

        if (this.elements.statusText) {
            this.elements.statusText.textContent = isRunning ? 'Running' : 'Stopped';
        }

        if (this.elements.startBtn) {
            this.elements.startBtn.disabled = isRunning;
        }

        if (this.elements.stopBtn) {
            this.elements.stopBtn.disabled = !isRunning;
        }
    }

    updateFPS(stats) {
        if (!this.elements.fpsDisplay) return;

        if (stats && stats.fps !== undefined) {
            this.elements.fpsDisplay.textContent = `${Math.round(stats.fps)} FPS`;
        } else {
            this.elements.fpsDisplay.textContent = '-- FPS';
        }
    }

    updateStats(status) {
        if (!status || !this.elements.infoPanel) return;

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
        if (this.elements.selectModeBtn) {
            this.elements.selectModeBtn.classList.toggle('active', mode === 'select');
        }
        if (this.elements.panModeBtn) {
            this.elements.panModeBtn.classList.toggle('active', mode === 'pan');
        }
        this.app.canvas.setMode(mode);
    }

    updateZoomDisplay(percent) {
        this.elements.zoomDisplay.textContent = `${percent}%`;
    }

    showContextMenu(x, y, node) {
        if (!this.elements.contextMenu) return;
        this.elements.contextMenu.style.left = x + 'px';
        this.elements.contextMenu.style.top = y + 'px';
        this.elements.contextMenu.style.display = 'block';
        this.elements.contextMenu.dataset.nodeId = node.id;
    }

    hideContextMenu() {
        if (!this.elements.contextMenu) return;
        this.elements.contextMenu.style.display = 'none';
    }

    async showLoadDialog() {
        if (!this.elements.modal || !this.elements.modalBody) return;

        try {
            const slots = await this.app.api.getSlots();

            this.elements.modalTitle.textContent = 'Load Pipeline';
            this.elements.modalBody.innerHTML = '<div id="slot-list" class="slot-list"></div>';

            const list = this.elements.modalBody.querySelector('#slot-list');

            if (slots.length === 0) {
                list.innerHTML = '<div class="slot-item">No saved pipelines</div>';
            } else {
                slots.forEach(slot => {
                    const item = document.createElement('div');
                    item.className = 'slot-item';
                    item.dataset.slotId = slot.id;
                    item.textContent = slot.name || `Slot ${slot.id}`;
                    item.addEventListener('click', () => {
                        list.querySelectorAll('.slot-item').forEach(i => i.classList.remove('selected'));
                        item.classList.add('selected');
                    });
                    list.appendChild(item);
                });
            }

            // Set up confirm button
            this.elements.modalConfirm.textContent = 'Load';
            this.elements.modalConfirm.onclick = () => {
                const selected = list.querySelector('.slot-item.selected');
                if (selected) {
                    this.app.loadSlot(parseInt(selected.dataset.slotId));
                    this.hideModal();
                }
            };

            // Set up cancel button
            this.elements.modalCancel.onclick = () => this.hideModal();
            this.elements.modalClose.onclick = () => this.hideModal();

            this.elements.modal.style.display = 'flex';
        } catch (error) {
            this.showToast('Failed to load slot list', 'error');
        }
    }

    hideLoadDialog() {
        this.hideModal();
    }

    showSaveDialog() {
        if (!this.elements.modal || !this.elements.modalBody) return;

        this.elements.modalTitle.textContent = 'Save Pipeline';
        this.elements.modalBody.innerHTML = `
            <div class="form-group">
                <label for="slot-id">Slot Number:</label>
                <input type="number" id="slot-id" class="form-control" min="0" max="99" value="0">
            </div>
        `;

        // Set up confirm button
        this.elements.modalConfirm.textContent = 'Save';
        this.elements.modalConfirm.onclick = () => {
            const slotId = parseInt(this.elements.modalBody.querySelector('#slot-id').value);
            this.app.saveSlot(slotId);
            this.hideModal();
        };

        // Set up cancel button
        this.elements.modalCancel.onclick = () => this.hideModal();
        this.elements.modalClose.onclick = () => this.hideModal();

        this.elements.modal.style.display = 'flex';
        this.elements.modalBody.querySelector('#slot-id').focus();
    }

    hideSaveDialog() {
        this.hideModal();
    }

    hideModal() {
        if (!this.elements.modal) return;
        this.elements.modal.style.display = 'none';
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

    showPreview(moduleId, isRunning) {
        if (!this.elements.previewImage || !this.elements.previewEmpty) return;

        if (isRunning && moduleId) {
            // Show the stream
            this.elements.previewImage.src = this.app.api.getStreamURL(moduleId, 2);
            this.elements.previewImage.style.display = 'block';
            this.elements.previewEmpty.style.display = 'none';
        } else {
            // Show empty state
            this.elements.previewImage.style.display = 'none';
            this.elements.previewEmpty.style.display = 'block';
            this.elements.previewEmpty.textContent = isRunning
                ? 'Select a module with output to preview'
                : 'Start the pipeline to see preview';
        }
    }

    hidePreview() {
        if (!this.elements.previewImage || !this.elements.previewEmpty) return;

        this.elements.previewImage.style.display = 'none';
        this.elements.previewImage.src = '';
        this.elements.previewEmpty.style.display = 'block';
        this.elements.previewEmpty.textContent = 'Select a module with output to preview';
    }
}
