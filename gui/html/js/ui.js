import { isBypassed } from './canvas.js';
import { portTypeInfo, imageHint } from './porttypes.js';
// UI Manager - Handles all interface updates

import { MODULE_GROUPS } from './modulegroups.js';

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
            moduleCategories: document.getElementById('module-categories'),

            // Navigation
            runBtn: document.getElementById('btn-run'),
            stopBtn: document.getElementById('btn-stop'),
            layoutBtn: document.getElementById('btn-autolayout'),
            loadBtn: document.getElementById('btn-load'),
            saveBtn: document.getElementById('btn-save'),
            statusIndicator: document.getElementById('status-indicator'),
            statusText: document.getElementById('status-text'),
            fpsDisplay: document.getElementById('fps-display'),

            // Canvas controls
            zoomInBtn: document.getElementById('btn-zoom-in'),
            zoomOutBtn: document.getElementById('btn-zoom-out'),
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

            // Status Bar
            statusBar: document.getElementById('status-bar'),
            statusMessage: document.getElementById('status-message')
        };

        this.statusTimeout = null;
        this.setupEventListeners();
    }

    setupEventListeners() {
        // Module search
        this.elements.moduleSearch.addEventListener('input', (e) => {
            this.filterModules(e.target.value);
        });

        // Foldable side panels (modules, inspector) for more pipeline room; remembered
        document.querySelectorAll('.sidebar[data-fold-key]').forEach(panel => {
            const key = panel.dataset.foldKey;
            const setFolded = (folded) => {
                panel.classList.toggle('collapsed', folded);
                try { localStorage.setItem(key, folded ? '1' : '0'); } catch (e) { /* storage unavailable */ }
                // the canvas sizes itself on window resize
                requestAnimationFrame(() => window.dispatchEvent(new Event('resize')));
            };
            panel.querySelector('.sidebar-collapse')?.addEventListener('click', () => setFolded(true));
            panel.querySelector('.sidebar-expand')?.addEventListener('click', () => setFolded(false));
            let folded = false;
            try { folded = localStorage.getItem(key) === '1'; } catch (e) { /* storage unavailable */ }
            if (folded) setFolded(true);
        });

        // Tabs
        this.elements.tabs.forEach(tab => {
            tab.addEventListener('click', () => {
                this.switchTab(tab.dataset.tab);
            });
        });

        // Zoom controls
        this.elements.zoomInBtn.addEventListener('click', () => {
            this.app.canvas.zoomIn();
        });

        this.elements.zoomOutBtn.addEventListener('click', () => {
            this.app.canvas.zoomOut();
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
                } else if (action === 'bypass' && nodeId) {
                    this.app.toggleBypass(nodeId);
                } else if (action === 'disconnect-all' && nodeId) {
                    this.app.disconnectAll(nodeId);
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
        this.buildModuleGroups(modules);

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
            item.dataset.group = module.group || 'Other';
            item.dataset.task = module.task || '';
            item.dataset.tags = (module.tags || []).join(' ');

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
                    ${module.engine && module.engine !== 'cpu' ? `<span class="module-engine ${module.engine}" title="Runs on ${module.engine === 'gpu' ? 'the GPU (Metal)' : 'an ML model (ONNX / CoreML)'}">${module.engine.toUpperCase()}</span>` : ''}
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

        this.buildTagFilter(modules);
        this.applyModuleFilter();
    }

    // Tag dropdown (preset tags, see tests/integration/test_presets.py)
    buildTagFilter(modules) {
        const select = document.getElementById('module-tag');
        if (!select) return;
        const tags = [...new Set(modules.flatMap(m => m.tags || []))].sort();
        select.innerHTML = '<option value="">All tags</option>' +
            tags.map(t => `<option value="${t}">${t} (${modules.filter(m => (m.tags || []).includes(t)).length})</option>`).join('');
        select.value = tags.includes(this.moduleTag) ? this.moduleTag : '';
        this.moduleTag = select.value;
        if (!select.dataset.bound) {
            select.dataset.bound = '1';
            select.addEventListener('change', () => { this.moduleTag = select.value; this.applyModuleFilter(); });
        }
    }

    // Sidebar groups (fine-grained categories), in MODULE_GROUPS order
    buildModuleGroups(modules) {
        const bar = this.elements.moduleCategories;
        if (!bar) return;
        const groups = [];
        modules.forEach(m => {
            const g = m.group || 'Other';
            if (!groups.includes(g)) groups.push(g);
        });
        const order = MODULE_GROUPS.map(([g]) => g);
        groups.sort((a, b) => {
            const ia = order.indexOf(a), ib = order.indexOf(b);
            return (ia < 0 ? 999 : ia) - (ib < 0 ? 999 : ib) || a.localeCompare(b);
        });

        bar.innerHTML = '';
        const add = (key, label, count) => {
            const b = document.createElement('button');
            b.type = 'button';
            b.className = 'module-group';
            b.dataset.group = key;
            const name = document.createElement('span');
            name.textContent = label;
            const n = document.createElement('span');
            n.className = 'category-count';
            n.textContent = count;
            b.append(name, n);
            b.addEventListener('click', () => this.selectCategory(key));
            bar.appendChild(b);
        };
        add('all', 'All', modules.length);
        groups.forEach(g => add(g, g, modules.filter(m => (m.group || 'Other') === g).length));

        let current = 'all';
        try { current = localStorage.getItem('mantle.moduleGroup') || 'all'; } catch (e) { /* storage unavailable */ }
        if (current !== 'all' && !groups.includes(current)) current = 'all';
        this.currentGroup = current;
        this.moduleQuery = this.moduleQuery || '';
        this.updateGroupButtons();
    }

    updateGroupButtons() {
        this.elements.moduleCategories?.querySelectorAll('.module-group').forEach(b =>
            b.classList.toggle('active', b.dataset.group === this.currentGroup));
    }

    // Show modules matching the selected group and the search text.
    // While searching, all groups are searched.
    applyModuleFilter() {
        const q = (this.moduleQuery || '').toLowerCase();
        this.elements.moduleList.querySelectorAll('.module-item').forEach(item => {
            const inGroup = q !== '' || this.currentGroup === 'all' || item.dataset.group === this.currentGroup;
            const inTag = !this.moduleTag || item.dataset.tags.split(' ').includes(this.moduleTag);
            const text = [item.dataset.module, item.dataset.group, item.dataset.task, item.dataset.tags, item.textContent || ''].join(' ').toLowerCase();
            item.style.display = inGroup && inTag && (q === '' || text.includes(q)) ? 'block' : 'none';
        });
    }

    filterModules(query) {
        this.moduleQuery = query;
        this.applyModuleFilter();
    }

    selectCategory(category) {
        this.currentGroup = category;
        try { localStorage.setItem('mantle.moduleGroup', category); } catch (e) { /* storage unavailable */ }
        this.updateGroupButtons();
        this.applyModuleFilter();
    }

    switchTab(tabName) {
        this.currentTab = tabName;

        // Update tab buttons
        this.elements.tabs.forEach(tab => {
            tab.classList.toggle('active', tab.dataset.tab === tabName);
        });

        // Update tab contents
        this.elements.tabContents.forEach(content => {
            content.classList.toggle('active', content.id === `tab-${tabName}`);
        });
    }

    updateStatus(status, paused = false) {
        // true/false, or 'starting' / 'offline'
        let state = status === true ? 'running' : status === false ? 'stopped'
            : (typeof status === 'string' ? status : (status?.status === 'running' ? 'running' : 'stopped'));
        const isRunning = state === 'running';
        if (isRunning && paused) state = 'paused';
        const text = { running: 'Running', paused: 'Paused', stopped: 'Stopped', starting: 'Starting…', offline: 'Server offline' }[state];
        const tip = {
            running: 'Pipeline is running',
            paused: 'Paused on one frame - property changes re-run it',
            stopped: 'Pipeline is stopped - press Start',
            starting: 'Starting the pipeline…',
            offline: 'Cannot reach the mantle server - is it running?'
        }[state];

        if (this.elements.statusIndicator) {
            this.elements.statusIndicator.className = 'status-indicator ' + state;
            this.elements.statusIndicator.title = tip;
        }
        const label = this.elements.statusText || this.elements.statusIndicator;
        if (label && label.textContent !== text) label.textContent = text;

        // one button: Start (stopped) / Pause (running) / Resume (paused); Stop beside it
        const run = this.elements.runBtn;
        if (run) {
            const mode = state === 'paused' ? 'resume' : isRunning ? 'pause' : 'start';
            const label = { start: 'Start', pause: 'Pause', resume: 'Resume' }[mode];
            run.className = 'btn btn-run ' + mode;
            run.disabled = state === 'starting' || state === 'offline' || this.app.pipelineBusy;
            run.title = {
                start: 'Start the pipeline (Space)',
                pause: 'Pause the pipeline on the current frame: changes re-run it (Space)',
                resume: 'Resume the pipeline (Space)'
            }[mode];
            const el = run.querySelector('.btn-label');
            if (el && el.textContent !== label) el.textContent = label;
        }
        if (this.elements.stopBtn) {
            this.elements.stopBtn.disabled = !isRunning || this.app.pipelineBusy;
        }
    }

    // stats: { moduleId: { average_fps, average_process_time (s), average_wait_time, total_process_frame, ... } }
    // Pipeline FPS = the slowest source module (camera/video/image); CPU = sum of module time per frame.
    perfSummary(stats) {
        const modules = this.lastStatus?.modules || {};
        const entries = Object.entries(stats || {}).filter(([, s]) => s && s.active !== 0 && s.average_fps > 0);
        if (!entries.length) return null;
        const sources = entries.filter(([id]) => !(modules[id]?.inputs || []).length);
        const fpsOf = (list) => list.map(([, s]) => s.average_fps).filter(f => f > 0);
        const fpsList = fpsOf(sources).length ? fpsOf(sources) : fpsOf(entries);
        const fps = fpsList.length ? Math.min(...fpsList) : 0;
        const cpuMs = entries.reduce((a, [, s]) => a + (s.average_process_time || 0) * 1000, 0);
        let slowest = null;
        for (const [id, s] of entries) {
            if (!slowest || s.average_process_time > slowest.s.average_process_time) slowest = { id, s };
        }
        return { fps, cpuMs, slowest, budgetMs: fps > 0 ? 1000 / fps : 33.3 };
    }

    updateFPS(stats) {
        const el = this.elements.fpsDisplay;
        if (!el) return;
        const sum = this.perfSummary(stats);
        if (!sum || !this.app.isRunning) {
            el.textContent = 'FPS: --';
            el.title = 'Start the pipeline to see performance';
            el.className = 'fps-display';
            return;
        }
        // a running export (VideoWriter) is what matters most: show its progress
        const rec = Object.values(stats || {}).find(s => s && typeof s.progress === 'number' && /^REC|writing|saved/.test(s.status || ''));
        el.textContent = `${sum.fps.toFixed(0)} FPS · ${sum.cpuMs.toFixed(1)} ms` + (rec ? ` · ${rec.status}` : '');
        const load = sum.cpuMs / sum.budgetMs;
        el.className = 'fps-display ' + (load > 0.9 ? 'perf-bad' : load > 0.6 ? 'perf-warn' : 'perf-ok');
        el.title = `Pipeline: ${sum.fps.toFixed(1)} frames/s (slowest source)\n` +
            `Processing: ${sum.cpuMs.toFixed(1)} ms per frame across all modules (${Math.round(load * 100)}% of the frame time)\n` +
            (sum.slowest ? `Slowest module: ${sum.slowest.id} (${(sum.slowest.s.average_process_time * 1000).toFixed(1)} ms)` : '');
    }

    updateStats(status) {
        if (!status || !this.elements.infoPanel) return;
        this.lastStatus = status;
        const ver = document.getElementById('app-version');
        if (ver && status.version) ver.textContent = `v${status.version}`;

        const esc = (v) => String(v ?? '').replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
        const modules = status.modules || {};
        const moduleCount = Object.keys(modules).length;
        const connections = this.app.canvas.connections;
        const selectedId = this.app.selectedModule;
        const mod = selectedId ? modules[selectedId] : null;

        let html = '';
        if (mod) {
            const portRows = (ports, dir) => ports.map((p, i) => {
                const t = portTypeInfo(p.type);
                const hint = imageHint(p);
                let link;
                if (dir === 'in') {
                    const c = connections.find(c => c.to === selectedId && c.toIdx === i);
                    link = c ? `from <b>${esc(c.from)}</b> · ${c.fromIdx}` : '<span class="muted">not connected</span>';
                } else {
                    const cs = connections.filter(c => c.from === selectedId && c.fromIdx === i);
                    link = cs.length ? 'to ' + cs.map(c => `<b>${esc(c.to)}</b> · ${c.toIdx}`).join(', ') : '<span class="muted">not connected</span>';
                }
                return `
                    <div class="port-row">
                        <span class="port-dot" style="--c:${t.color}"></span>
                        <div class="port-main">
                            <div><b>${i}</b> ${esc(p.name)} <span class="type-badge" style="--c:${t.color}">${esc(t.label)}${hint ? ' ' + hint : ''}</span> <code>${esc(p.type)}</code></div>
                            ${p.description ? `<div class="port-desc">${esc(p.description)}</div>` : ''}
                            <div class="port-link">${link}</div>
                        </div>
                    </div>`;
            }).join('');

            const infos = mod.propertiesInfos || {};
            const props = Object.keys(infos)
                .filter(k => !['id', 'x', 'y', 'gui_feedback', 'use_thread', 'bypass'].includes(k) && infos[k].group !== 'Internal')
                .sort((a, b) => (infos[a].order ?? 1e9) - (infos[b].order ?? 1e9))
                .map(k => {
                    const pi = infos[k] || {};
                    const range = (pi.min !== undefined || pi.max !== undefined)
                        ? ` · ${pi.min ?? '…'}–${pi.max ?? '…'}` : '';
                    const choices = pi.choices ? ` · ${esc(String(pi.choices).split(';').join(' / '))}` : '';
                    return `
                        <div class="prop-row">
                            <div><b>${esc(k)}</b> <span class="muted">${esc(pi.type || '')}${range}${choices}</span>
                                 <span class="prop-val">${esc(mod.properties?.[k])}</span></div>
                            ${pi.description ? `<div class="port-desc">${esc(pi.description)}</div>` : ''}
                        </div>`;
                }).join('');

            html += `
                <div class="info-section">
                    <h4>${esc(mod.name)} <span class="muted">${esc(selectedId)}</span></h4>
                    <p class="module-desc">${esc(mod.description || 'No description.')}</p>
                    <div class="info-row"><span class="info-label">Author:</span><span class="info-value">${esc(mod.author || '—')}</span></div>
                </div>
                ${(mod.inputs || []).length ? `<div class="info-section"><h4>Inputs</h4>${portRows(mod.inputs, 'in')}</div>` : ''}
                ${(mod.outputs || []).length ? `<div class="info-section"><h4>Outputs</h4>${portRows(mod.outputs, 'out')}</div>` : ''}
                ${props ? `<div class="info-section"><h4>Properties</h4>${props}</div>` : ''}`;
        } else {
            html += `<div class="info-section"><p class="muted">Select a module to see its description, inputs/outputs and properties.</p></div>`;
        }

        // ---- performance
        const stats = this.app.stats || {};
        const sum = this.app.isRunning ? this.perfSummary(stats) : null;
        const ms = (s) => ((s?.average_process_time || 0) * 1000);
        if (mod && sum && stats[selectedId]) {
            const s = stats[selectedId];
            html += `
                <div class="info-section">
                    <h4>Performance</h4>
                    ${s.status ? `<div class="info-row"><span class="info-label">Status:</span><span class="info-value">${esc(s.status)}</span></div>` : ''}
                    ${typeof s.progress === 'number' ? `<div class="info-row"><span class="info-label">Progress:</span><span class="info-value">${(s.progress * 100).toFixed(1)}%</span></div>` : ''}
                    <div class="info-row"><span class="info-label">Rate:</span><span class="info-value">${s.average_fps.toFixed(1)} fps</span></div>
                    <div class="info-row"><span class="info-label">Processing:</span><span class="info-value">${ms(s).toFixed(2)} ms / frame</span></div>
                    <div class="info-row"><span class="info-label">Waiting:</span><span class="info-value">${((s.average_wait_time || 0) * 1000).toFixed(1)} ms / frame</span></div>
                    <div class="info-row"><span class="info-label">Frames:</span><span class="info-value">${s.total_process_frame}</span></div>
                    <div class="info-row"><span class="info-label">Share of frame time:</span><span class="info-value">${Math.round(ms(s) / sum.budgetMs * 100)}%</span></div>
                </div>`;
        }
        if (sum) {
            const rows = Object.entries(stats)
                .filter(([, s]) => s.total_process_frame > 0 || s.average_fps > 0)   // sinks like Dump never "process"
                .sort((a, b) => ms(b[1]) - ms(a[1]))
                .map(([id, s]) => {
                    const share = Math.min(1, ms(s) / sum.budgetMs);
                    const cls = share > 0.6 ? 'perf-bad' : share > 0.3 ? 'perf-warn' : 'perf-ok';
                    const isSlow = sum.slowest && sum.slowest.id === id && ms(s) > 1;
                    return `
                        <tr class="${id === selectedId ? 'sel' : ''}">
                            <td title="${esc(modules[id]?.name || '')}">${esc(id)}${isSlow ? ' <span class="slow-tag">slowest</span>' : ''}</td>
                            <td class="num">${s.average_fps.toFixed(0)}</td>
                            <td class="num">${ms(s).toFixed(1)}</td>
                            <td class="bar"><span class="${cls}" style="width:${(share * 100).toFixed(0)}%"></span></td>
                        </tr>`;
                }).join('');
            html += `
                <div class="info-section">
                    <h4>Pipeline performance</h4>
                    <div class="info-row"><span class="info-label">Frame rate:</span><span class="info-value">${sum.fps.toFixed(1)} fps</span></div>
                    <div class="info-row"><span class="info-label">Processing / frame:</span><span class="info-value">${sum.cpuMs.toFixed(1)} ms of ${sum.budgetMs.toFixed(1)} ms</span></div>
                    <table class="perf-table">
                        <thead><tr><th>Module</th><th class="num">fps</th><th class="num">ms</th><th>load</th></tr></thead>
                        <tbody>${rows}</tbody>
                    </table>
                    <p class="muted perf-note">ms = processing time per frame (1 s average). Load = share of the time available per frame.</p>
                </div>`;
        } else {
            html += `<div class="info-section"><h4>Performance</h4><p class="muted">Start the pipeline to see frame rates and processing times.</p></div>`;
        }

        html += `
            <div class="info-section">
                <h4>Pipeline</h4>
                <div class="info-row"><span class="info-label">Status:</span><span class="info-value">${status.running ? 'Running' : 'Stopped'}</span></div>
                <div class="info-row"><span class="info-label">Modules:</span><span class="info-value">${moduleCount}</span></div>
                <div class="info-row"><span class="info-label">Connections:</span><span class="info-value">${connections.length}</span></div>
            </div>`;

        // only touch the DOM when something changed (keeps scroll position)
        if (html !== this.lastInfoHtml) {
            this.lastInfoHtml = html;
            this.elements.infoPanel.innerHTML = html;
        }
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
        const bypass = this.elements.contextMenu.querySelector('[data-action="bypass"]');
        if (bypass) {
            bypass.hidden = !(node.inputs || []).length;   // sources have nothing to pass through
            bypass.textContent = isBypassed(node) ? 'Enable module (B)' : 'Bypass (B)';
        }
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
                    item.textContent = slot.lastmod
                        ? `Slot ${slot.id} — saved ${new Date(slot.lastmod * 1000).toLocaleString()}`
                        : `Slot ${slot.id} — empty`;
                    if (!slot.lastmod) item.classList.add('empty');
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

    async showPresetDialog() {
        if (!this.elements.modal || !this.elements.modalBody) return;
        let presets;
        try {
            presets = await this.app.api.getPresets();
        } catch (error) {
            this.showToast('Failed to load preset list', 'error');
            return;
        }
        const ALL = 'All';
        const remembered = (key) => {
            try { return localStorage.getItem(key); } catch (e) { return null; /* storage unavailable */ }
        };
        const remember = (key, value) => {
            try { localStorage.setItem(key, value); } catch (e) { /* storage unavailable */ }
        };

        this.elements.modalTitle.textContent = 'Presets';
        this.elements.modalBody.innerHTML = `
            <p class="preset-hint">Loading replaces the current pipeline.</p>
            <div class="preset-source">
                <span>Source</span>
                <button type="button" class="preset-category" data-source="camera">Camera</button>
                <button type="button" class="preset-category" data-source="video">Video</button>
                <span class="preset-source-note"></span>
            </div>
            <div class="preset-categories"></div>
            <div class="preset-tags"></div>
            <div class="slot-list preset-list"></div>`;
        const find = (selector) => this.elements.modalBody.querySelector(selector);
        const list = find('.preset-list');
        const bar = find('.preset-categories');
        const tagBar = find('.preset-tags');
        const sourceNote = find('.preset-source-note');
        const sourceButtons = [...this.elements.modalBody.querySelectorAll('[data-source]')];

        // categories in preset order (presets are sorted by file name)
        const categories = [ALL, ...new Set(presets.map(p => p.category))];
        const tags = [...new Set(presets.flatMap(p => p.tags))].sort();
        let category = remembered('mantle.presetCategory');
        if (!categories.includes(category)) category = ALL;
        let source = remembered('mantle.presetSource') === 'video' ? 'video' : 'camera';
        let selected = null;
        const activeTags = new Set();

        const hasTags = (p) => [...activeTags].every(t => p.tags.includes(t));
        const inCategory = (p, cat) => cat === ALL || p.category === cat;
        const load = (p) => {
            this.app.loadPreset(p.name, p.title, p.sources.includes(source) ? source : null);
            this.hideModal();
        };
        const chip = (text, className, active, onClick) => {
            const b = document.createElement('button');
            b.type = 'button';
            b.className = className;
            b.textContent = text;
            b.classList.toggle('active', active);
            b.addEventListener('click', onClick);
            return b;
        };

        const showSource = () => {
            const fixed = selected !== null && selected.sources.length === 0;
            sourceButtons.forEach(b => {
                b.disabled = fixed;
                b.classList.toggle('active', !fixed && b.dataset.source === source);
            });
            sourceNote.textContent = fixed ? 'This preset has its own source.' : '';
        };
        const select = (p) => {
            selected = p;
            list.querySelectorAll('.preset-item').forEach(i => i.classList.toggle('selected', p !== null && i.dataset.name === p.name));
            showSource();
        };
        // categories and tags show how many presets a click would leave
        const refresh = () => {
            const shown = presets.filter(p => inCategory(p, category) && hasTags(p));
            bar.replaceChildren(...categories.map(cat => {
                const n = presets.filter(p => inCategory(p, cat) && hasTags(p)).length;
                const b = chip(`${cat} (${n})`, 'preset-category', cat === category, () => {
                    category = cat;
                    remember('mantle.presetCategory', cat);
                    refresh();
                });
                b.disabled = n === 0;
                return b;
            }));
            tagBar.replaceChildren(...tags.filter(t => shown.some(p => p.tags.includes(t))).map(t => {
                const n = shown.filter(p => p.tags.includes(t)).length;
                return chip(`${t} ${n}`, 'preset-tag', activeTags.has(t), () => {
                    if (!activeTags.delete(t)) activeTags.add(t);
                    refresh();
                });
            }));
            list.querySelectorAll('.preset-item').forEach((item, i) => {
                item.style.display = shown.includes(presets[i]) ? '' : 'none';
            });
            list.scrollTop = 0;
            if (selected && !shown.includes(selected)) select(null);
        };

        if (presets.length === 0) list.innerHTML = '<div class="slot-item">No presets found in presets/</div>';
        presets.forEach(p => {
            const item = document.createElement('div');
            item.className = 'slot-item preset-item';
            item.dataset.name = p.name;
            const part = (className, text) => {
                const d = document.createElement('div');
                d.className = className;
                d.textContent = text;
                return d;
            };
            item.append(part('preset-title', p.title), part('preset-desc', p.description), part('preset-item-tags', p.tags.join(' · ')));
            item.addEventListener('click', () => select(p));
            item.addEventListener('dblclick', () => load(p));
            list.appendChild(item);
        });
        sourceButtons.forEach(b => b.addEventListener('click', () => {
            source = b.dataset.source;
            remember('mantle.presetSource', source);
            showSource();
        }));
        refresh();
        showSource();

        this.elements.modalConfirm.textContent = 'Load';
        this.elements.modalConfirm.onclick = () => { if (selected) load(selected); };
        this.elements.modalCancel.onclick = () => this.hideModal();
        this.elements.modalClose.onclick = () => this.hideModal();
        this.elements.modal.style.display = 'flex';
    }

    showSaveDialog() {
        if (!this.elements.modal || !this.elements.modalBody) return;

        this.elements.modalTitle.textContent = 'Save Pipeline';
        this.elements.modalBody.innerHTML = `
            <div class="form-group">
                <label for="slot-id">Slot Number:</label>
                <input type="number" id="slot-id" class="form-control" min="1" max="10" value="1">
                <small>Slots 1–10</small>
            </div>
        `;

        // Set up confirm button
        this.elements.modalConfirm.textContent = 'Save';
        this.elements.modalConfirm.onclick = () => {
            const slotId = parseInt(this.elements.modalBody.querySelector('#slot-id').value);
            if (!(slotId >= 1 && slotId <= 10)) {
                this.showToast('Slot must be between 1 and 10', 'error');
                return;
            }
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
        // Clear any existing timeout
        if (this.statusTimeout) {
            clearTimeout(this.statusTimeout);
        }

        // Update message
        this.elements.statusMessage.textContent = message;

        // Remove all type classes
        this.elements.statusBar.classList.remove('success', 'error', 'warning', 'info');

        // Add the new type class
        if (type !== 'info') {
            this.elements.statusBar.classList.add(type);
        }

        // Auto-clear after 5 seconds
        this.statusTimeout = setTimeout(() => {
            this.elements.statusMessage.textContent = '';
            this.elements.statusBar.classList.remove('success', 'error', 'warning', 'info');
        }, 5000);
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
            image.src = this.app.api.getStreamURL(moduleId, 1920) + '&t=' + Date.now();
            image.style.display = 'block';
        } else {
            image.style.display = 'none';
        }
    }

    showPreview(moduleId, isRunning) {
        if (!this.elements.previewImage || !this.elements.previewEmpty) return;

        if (isRunning && moduleId) {
            // Show the stream. Called on every status poll: only (re)connect when
            // the module changed, else the MJPEG stream restarts and never shows.
            if (this.previewModule !== moduleId || !this.elements.previewImage.src) {
                this.previewModule = moduleId;
                this.elements.previewImage.onerror = () => { this.previewModule = null; };
                this.elements.previewImage.src = this.app.api.getStreamURL(moduleId, 960);
            }
            this.elements.previewImage.style.display = 'block';
            this.elements.previewEmpty.style.display = 'none';
        } else {
            // Show empty state
            this.previewModule = null;
            this.elements.previewImage.removeAttribute('src');
            this.elements.previewImage.style.display = 'none';
            this.elements.previewEmpty.style.display = 'block';
            this.elements.previewEmpty.textContent = isRunning
                ? 'Select a module with output to preview'
                : 'Start the pipeline to see preview';
        }
    }

    hidePreview() {
        if (!this.elements.previewImage || !this.elements.previewEmpty) return;

        this.previewModule = null;
        this.elements.previewImage.style.display = 'none';
        this.elements.previewImage.removeAttribute('src');
        this.elements.previewEmpty.style.display = 'block';
        this.elements.previewEmpty.textContent = 'Select a module with output to preview';
    }
}
