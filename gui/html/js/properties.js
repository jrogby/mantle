// Property Editor - Dynamic property form generation

import { FilePicker } from './filepicker.js';

export class PropertyEditor {
    static GROUP_HELP = {
        'Model settings': 'Belong to the selected model: each model keeps its own values, switching models brings them back. ↺ = the model\'s default.',
        'Custom model input': 'What the custom model file expects. Built-in models set these themselves.',
    };

    constructor(app) {
        this.app = app;
        this.currentModule = null;
        this.panel = document.getElementById('properties-content');

        // Instant-apply state, per property key:
        //   timers:   debounce timers for text/number/slider input
        //   inflight: key -> true while a request is being sent
        //   queued:   key -> latest value waiting for the in-flight request to finish
        this.debounceMs = 250;
        this.timers = new Map();
        this.inflight = new Map();
        this.queued = new Map();
        this.filePicker = new FilePicker(app);
    }

    setHeader(text) {
        const h = document.getElementById('selected-module-name');
        if (h) h.textContent = text;
    }

    show(node) {
        this.flushPending();
        this.currentModule = node;
        this.setHeader(`${node.name} · ${node.id}`);
        this.render();
    }

    hide() {
        this.flushPending();
        this.currentModule = null;
        this.setHeader('No Selection');
        if (this.panel) {
            this.panel.innerHTML = '<p class="empty-state">Select a module to edit properties</p>';
        }
    }

    render() {
        if (!this.currentModule) {
            this.hide();
            return;
        }

        if (!this.panel) {
            console.warn('Properties panel not found');
            return;
        }

        const node = this.currentModule;
        const props = node.propertiesInfos || {};
        const values = node.properties || {};

        let html = `
            <div class="property-header">
                <h3>${node.name}</h3>
                <span class="module-id">${node.id}</span>
                <button type="button" class="btn-reset-all" title="Reset every setting of this module to its default (and forget the values remembered per model)">Reset all</button>
            </div>
            <form class="property-form">
        `;

        // properties in creation order, in sections ('group'); Advanced and Module last, folded
        const keys = Object.keys(props)
            .filter(k => !['x', 'y', 'id', 'gui_feedback'].includes(k) && props[k].group !== 'Internal')
            // nothing to pass through without inputs (sources)
            .filter(k => !(k === 'bypass' && !(node.inputs || []).length))
            .sort((a, b) => (props[a].order ?? 1e9) - (props[b].order ?? 1e9));
        const groups = new Map();
        keys.forEach(k => {
            const g = props[k].group || '';
            if (!groups.has(g)) groups.set(g, []);
            groups.get(g).push(k);
        });
        const folded = ['Advanced', 'Module'];
        const tail = ['Custom model input', 'Advanced', 'Module'];  // always last, in this order
        const names = [...groups.keys()].sort((a, b) =>
            (a === '' ? -1 : 0) - (b === '' ? -1 : 0) || tail.indexOf(a) - tail.indexOf(b));
        if (!this.openGroups) this.openGroups = new Set();
        const sectioned = names.length > 1;
        names.forEach(g => {
            if (sectioned) {
                const open = folded.includes(g) ? this.openGroups.has(g) : !this.openGroups.has('-' + g);
                const help = PropertyEditor.GROUP_HELP[g];
                html += `<details class="prop-group" data-group="${this.escape(g)}"${open ? ' open' : ''}>
                    <summary${help ? ` data-help="${this.escape(help)}"` : ''}>${this.escape(g || 'General')}<span class="group-sub"></span></summary>`;
            }
            groups.get(g).forEach(key => { html += this.renderField(node, key, props[key], values); });
            if (sectioned) html += `</details>`;
        });

        html += `
            </form>
            <small class="form-help">Changes apply instantly.</small>
        `;

        this.panel.innerHTML = html;
        this.panel.querySelectorAll('details.prop-group').forEach(d => {
            d.addEventListener('toggle', () => {
                const g = d.dataset.group, f = folded.includes(g);
                const key = f ? g : '-' + g;
                if (d.open === f) this.openGroups.add(key); else this.openGroups.delete(key);
            });
        });
        this.applyVisibility();
        this.setupTooltips();
        this.panel.querySelectorAll('[data-reset]').forEach(btn => {
            btn.addEventListener('click', (e) => {
                e.preventDefault();
                this.reset(btn.dataset.reset);
            });
        });
        const all = this.panel.querySelector('.btn-reset-all');
        if (all) all.addEventListener('click', () => {
            if (confirm(`Reset every setting of ${node.id} to its default?`)) this.reset(null);
        });
        this.setupEventListeners();
    }

    // help texts: shown after hovering a setting for a moment, not always on screen
    setupTooltips() {
        if (!this.tooltip) {
            this.tooltip = document.createElement('div');
            this.tooltip.className = 'prop-tooltip';
            this.tooltip.hidden = true;
            document.body.appendChild(this.tooltip);
        }
        const tip = this.tooltip;
        const hide = () => { clearTimeout(this.tipTimer); tip.hidden = true; };
        this.panel.querySelectorAll('[data-help]').forEach(el => {
            el.addEventListener('mouseenter', () => {
                clearTimeout(this.tipTimer);
                this.tipTimer = setTimeout(() => {
                    tip.textContent = el.dataset.help;
                    tip.hidden = false;
                    // beside the panel (over the canvas), level with the setting; kept on screen
                    const r = el.getBoundingClientRect(), p = this.panel.getBoundingClientRect();
                    const w = tip.offsetWidth, h = tip.offsetHeight;
                    let left = p.right + 10;
                    if (left + w > window.innerWidth - 8) left = Math.max(8, p.left - w - 10);
                    const top = Math.min(Math.max(8, r.top), window.innerHeight - h - 8);
                    tip.style.left = `${left}px`;
                    tip.style.top = `${top}px`;
                }, 1200);
            });
            el.addEventListener('mouseleave', hide);
            el.addEventListener('mousedown', hide);
        });
        if (!this.scrollHooked) {
            this.scrollHooked = true;
            this.panel.addEventListener('scroll', hide, { passive: true });
        }
    }

    // show_if: "key=value", "key!=value", "key~text" (contains), against current values;
    // = and != take alternatives: "key=a|b|c" (any of them), "key!=a|b" (none of them)
    static showIf(cond, values) {
        if (!cond) return true;
        const m = cond.match(/^([\w]+)(!=|=|~)(.*)$/);
        if (!m) return true;
        const v = String(values?.[m[1]] ?? '');
        const alts = m[3].split('|');
        if (m[2] === '=') return alts.includes(v);
        if (m[2] === '!=') return !alts.includes(v);
        return v.includes(m[3]);
    }

    // which property picks the model ('preset' / 'detector'), if any
    static modelKey(infos) {
        if (!infos?.model) return null;
        return infos.preset ? 'preset' : infos.detector ? 'detector' : null;
    }

    applyVisibility() {
        const node = this.currentModule;
        if (!node || !this.panel) return;
        const infos = node.propertiesInfos || {}, values = node.properties || {};
        this.panel.querySelectorAll('.form-group[data-prop]').forEach(el => {
            el.hidden = !PropertyEditor.showIf(infos[el.dataset.prop]?.show_if, values);
        });
        this.panel.querySelectorAll('details.prop-group').forEach(d => {
            d.hidden = ![...d.querySelectorAll('.form-group[data-prop]')].some(el => !el.hidden);
        });
        // name the model the per-model settings belong to
        const mk = PropertyEditor.modelKey(infos);
        const sub = this.panel.querySelector('details[data-group="Model settings"] .group-sub');
        if (sub) sub.textContent = mk ? ` · ${values[mk]}` : '';
    }

    async reset(key) {
        const module = this.currentModule;
        if (!module) return;
        try {
            await this.app.api.resetModuleProperties(module.id, key);
            if (key) this.setStatus(key, 'ok', module);
        } catch (error) {
            this.app.ui.showToast(`Reset failed: ${error.message}`, 'error');
        }
        await this.refreshValues(true);
    }

    // Re-read the module from the server: one change can change other values
    // (a preset sets model, input size, remembered tuning...). Fields being
    // edited are left alone; everything else, defaults included, is updated.
    async refreshValues(force = false) {
        const module = this.currentModule;
        if (!module) return;
        let status;
        try {
            status = await this.app.api.getPipelineStatus();
        } catch (e) { return; }
        if (module !== this.currentModule) return;
        const mods = status?.status?.modules || [];
        const fresh = Array.isArray(mods) ? mods.find(m => m.id === module.id || m.properties?.id === module.id)
            : (mods[module.id] || Object.values(mods).find(m => m.properties?.id === module.id));
        if (!fresh) return;
        const oldProps = module.properties || {}, oldInfos = module.propertiesInfos || {};
        module.properties = fresh.properties;
        module.propertiesInfos = fresh.propertiesInfos;
        const keys = Object.keys(fresh.properties || {});
        const sameKeys = keys.length === Object.keys(oldProps).length;
        if (!sameKeys) return this.render();
        for (const key of keys) {
            const info = fresh.propertiesInfos[key] || {};
            const value = fresh.properties[key];
            const choicesChanged = (oldInfos[key]?.choices || '') !== (info.choices || '');
            if (choicesChanged) return this.render();
            const btn = this.panel.querySelector(`[data-reset="${CSS.escape(key)}"]`);
            if (btn) {
                btn.hidden = !this.differs(value, info);
                btn.title = `Reset to default: ${this.showValue(info.default, info)}`;
            }
            if (!force && oldProps[key] === value) continue;
            if (this.timers.has(key) || this.inflight.get(`${module.id}\u0000${key}`)) continue;  // user is changing it
            const input = this.panel.querySelector(`#prop-${CSS.escape(key)}`);
            if (!input || (document.activeElement === input && !force)) continue;
            if (input.type === 'checkbox') input.checked = value === 'true' || value === '1';
            else if (input.tagName === 'SELECT' || input.type !== 'number') input.value = value;
            else input.value = this.showValue(value, info);
            const slider = this.panel.querySelector(`#slider-${CSS.escape(key)}`);
            if (slider) slider.value = input.value;
        }
        this.applyVisibility();
    }

    renderField(node, key, info, values) {
        let html = '';
        {

            const value = values[key] !== undefined ? values[key] : info.default;
            // server sends choices as "a;b;c"; render those as a dropdown
            const type = (typeof info.choices === 'string' && info.choices.length) ? 'choice' : (info.type || 'string');

            html += `<div class="form-group" data-prop="${key}"${info.description ? ` data-help="${this.escape(info.description)}"` : ''}>`;
            const changed = this.differs(value, info);
            html += `<label for="prop-${key}">${this.formatLabel(key, node)}<span class="prop-status" data-status="${key}"></span>`
                + (info.default !== undefined ? `<button type="button" class="prop-reset" data-reset="${key}" title="Reset to default: ${this.escape(this.showValue(info.default, info))}"${changed ? '' : ' hidden'}>↺</button>` : '')
                + `</label>`;

            switch (type) {
                case 'integer':
                case 'int':
                    html += this.renderIntegerInput(key, value, info);
                    break;

                case 'double':
                case 'float':
                    html += this.renderFloatInput(key, value, info);
                    break;

                case 'string':
                    html += this.renderStringInput(key, value, info);
                    break;

                case 'boolean':
                case 'bool':
                    html += this.renderBooleanInput(key, value, info);
                    break;

                case 'choice':
                    html += this.renderChoiceInput(key, value, info);
                    break;

                default:
                    html += this.renderStringInput(key, value, info);
            }

            // the description is a tooltip (hover ~1 s), see setupTooltips

            // Add warning for critical file properties
            if ((key === 'filename' || key === 'file' || key === 'path') && (!value || value === '')) {
                html += `<small class="form-warning" style="color: #f48771;">⚠️ Required: Pipeline may crash if empty</small>`;
            }

            html += `</div>`;
        }
        return html;
    }

    renderIntegerInput(key, value, info) {
        const min = info.min !== undefined ? info.min : '';
        const max = info.max !== undefined ? info.max : '';

        return `
            <input
                type="number"
                id="prop-${key}"
                name="${key}"
                value="${value}"
                min="${min}"
                max="${max}"
                step="1"
                class="form-control"
            >
        `;
    }

    renderFloatInput(key, value, info) {
        // server sends doubles as "0.020000": show them trimmed (0.02)
        const num = Number(value);
        if (Number.isFinite(num)) value = String(Number(num.toFixed(6)));
        const min = info.min !== undefined ? info.min : '';
        const max = info.max !== undefined ? info.max : '';

        return `
            <div class="input-group">
                <input
                    type="number"
                    id="prop-${key}"
                    name="${key}"
                    value="${value}"
                    min="${min}"
                    max="${max}"
                    step="0.01"
                    class="form-control"
                >
                ${min !== '' && max !== '' ? `
                    <input
                        type="range"
                        id="slider-${key}"
                        min="${min}"
                        max="${max}"
                        value="${value}"
                        step="0.01"
                        class="form-slider"
                    >
                ` : ''}
            </div>
        `;
    }

    renderStringInput(key, value, info) {
        const v = this.escape(value ?? '');
        const kind = FilePicker.kindFor(this.currentModule?.name, key);
        if (kind !== null) {
            // file property: type a path, drop a file, or browse
            return `
                <div class="file-field" data-file="${key}" data-kind="${kind}">
                    <div class="file-row">
                        <input
                            type="text"
                            id="prop-${key}"
                            name="${key}"
                            value="${v}"
                            class="form-control"
                            spellcheck="false"
                            placeholder="Path, drop a file here, or browse"
                        >
                        <button type="button" class="btn btn-icon" data-browse="${key}" title="Browse for a file">
                            <svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor">
                                <path d="M9.828 3h3.982a2 2 0 0 1 1.992 2.181l-.637 7A2 2 0 0 1 13.174 14H2.825a2 2 0 0 1-1.991-1.819l-.637-7a1.99 1.99 0 0 1 .342-1.31L.5 3a2 2 0 0 1 2-2h3.672a2 2 0 0 1 1.414.586l.828.828A2 2 0 0 0 9.828 3zm-8.322.12C1.72 3.042 1.95 3 2.19 3h5.396l-.707-.707A1 1 0 0 0 6.172 2H2.5a1 1 0 0 0-1 .981l.006.139z"/>
                            </svg>
                        </button>
                    </div>
                    <div class="file-drop-hint">Drop file to use it</div>
                </div>
            `;
        }

        return `
            <input
                type="text"
                id="prop-${key}"
                name="${key}"
                value="${v}"
                class="form-control"
            >
        `;
    }

    // Put a chosen path into a file field and apply it right away
    setFileValue(key, path) {
        const input = this.panel.querySelector(`#prop-${CSS.escape(key)}`);
        if (!input || path == null) return;
        input.value = path;
        this.scheduleSet(key, 0);
    }

    renderBooleanInput(key, value, info) {
        const checked = value === true || value === 'true' || value === '1' || value === 1;

        return `
            <label class="checkbox-label">
                <input
                    type="checkbox"
                    id="prop-${key}"
                    name="${key}"
                    ${checked ? 'checked' : ''}
                >
                <span class="checkbox-custom"></span>
            </label>
        `;
    }

    renderChoiceInput(key, value, info) {
        const choices = Array.isArray(info.choices) ? info.choices
            : String(info.choices || '').split(';').filter(c => c.length);

        let html = `<select id="prop-${key}" name="${key}" class="form-control">`;

        choices.forEach(choice => {
            const selected = choice === value ? 'selected' : '';
            html += `<option value="${choice}" ${selected}>${choice}</option>`;
        });

        html += `</select>`;
        return html;
    }

    escape(s) {
        return String(s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
    }

    // value differs from the property's default (numbers compared as numbers)
    differs(value, info) {
        if (!info || info.default === undefined || value === undefined) return false;
        const a = String(value), b = String(info.default);
        if (['double', 'float', 'integer', 'int'].includes(info.type)) return Number(a) !== Number(b);
        if (['boolean', 'bool'].includes(info.type)) {
            const t = v => v === 'true' || v === '1';
            return t(a) !== t(b);
        }
        return a !== b;
    }

    showValue(v, info) {
        if (['double', 'float'].includes(info?.type) && Number.isFinite(Number(v))) return String(Number(Number(v).toFixed(6)));
        return String(v);
    }

    formatLabel(key, node) {
        const labels = { use_thread: 'Run in own thread', bypass: 'Bypass (pass input through)' };
        const own = node?.propertiesInfos?.[key]?.label;  // the module names it itself
        if (own) return own;
        // face modules: 'preset' picks the model, 'model' is its file
        const infos = node?.propertiesInfos || {};
        if (infos.model && (infos.preset || infos.detector)) Object.assign(labels, { preset: 'Model', detector: 'Model', model: 'Model file' });
        if (infos.template) labels.template = 'Face crop layout';
        if (labels[key]) return labels[key];
        // Convert snake_case or camelCase to Title Case
        return key
            .replace(/([A-Z])/g, ' $1')
            .replace(/_/g, ' ')
            .replace(/^./, str => str.toUpperCase())
            .trim();
    }

    setupEventListeners() {
        // Slider sync with number input
        this.panel.querySelectorAll('.form-slider').forEach(slider => {
            const key = slider.id.replace('slider-', '');
            const input = this.panel.querySelector(`#prop-${key}`);

            slider.addEventListener('input', () => {
                input.value = slider.value;
            });

            input.addEventListener('input', () => {
                slider.value = input.value;
            });
        });

        // File fields: browse dialog and drag-and-drop
        this.panel.querySelectorAll('[data-browse]').forEach(btn => {
            btn.addEventListener('click', async () => {
                const key = btn.dataset.browse;
                const field = btn.closest('.file-field');
                const input = this.panel.querySelector(`#prop-${CSS.escape(key)}`);
                const module = this.currentModule;
                const path = await this.filePicker.browse(field?.dataset.kind ?? '', input?.value);
                if (path != null && module === this.currentModule) this.setFileValue(key, path);
            });
        });
        this.panel.querySelectorAll('.file-field').forEach(field => {
            const key = field.dataset.file;
            let depth = 0;
            field.addEventListener('dragenter', (e) => {
                if (!e.dataTransfer?.types?.includes('Files')) return;
                e.preventDefault();
                depth++;
                field.classList.add('drag-over');
            });
            field.addEventListener('dragover', (e) => {
                if (!e.dataTransfer?.types?.includes('Files')) return;
                e.preventDefault();
                e.dataTransfer.dropEffect = 'copy';
            });
            field.addEventListener('dragleave', () => {
                if (--depth <= 0) { depth = 0; field.classList.remove('drag-over'); }
            });
            field.addEventListener('drop', async (e) => {
                e.preventDefault();
                depth = 0;
                field.classList.remove('drag-over');
                const file = e.dataTransfer?.files?.[0];
                if (!file) return;
                const module = this.currentModule;
                field.classList.add('uploading');
                this.setStatus(key, 'pending');
                this.app.ui.showToast(`Finding ${file.name}…`, 'info');
                try {
                    const { path, copied, ambiguous } = await this.filePicker.resolveDrop(file);
                    if (module === this.currentModule) this.setFileValue(key, path);
                    else this.send(module, key, path);
                    this.app.ui.showToast(copied
                        ? `Original of ${file.name} not found on disk; using a cached copy (${path})`
                        : `Using ${path}${ambiguous ? ' (several matches; use Browse to pick another)' : ''}`,
                        copied ? 'warning' : 'success');
                } catch (error) {
                    this.setStatus(key, 'error', module);
                    this.app.ui.showToast(`Could not use ${file.name}: ${error.message}`, 'error');
                } finally {
                    field.classList.remove('uploading');
                }
            });
        });

        // Instant apply: debounced for typing/sliders, immediate for checkbox/select
        const form = this.panel.querySelector('.property-form');
        form.addEventListener('submit', (e) => e.preventDefault());

        this.panel.querySelectorAll('[name]').forEach(input => {
            const key = input.name;
            const immediate = input.type === 'checkbox' || input.tagName === 'SELECT';
            if (immediate) {
                input.addEventListener('change', () => this.scheduleSet(key, 0));
            } else {
                input.addEventListener('input', () => this.scheduleSet(key, this.debounceMs));
                // commit right away on Enter / leaving the field
                input.addEventListener('change', () => this.scheduleSet(key, 0));
                input.addEventListener('keydown', (e) => {
                    if (e.key === 'Enter') { e.preventDefault(); this.scheduleSet(key, 0); }
                });
            }
        });

        // sliders drive their number input, debounced like typing
        this.panel.querySelectorAll('.form-slider').forEach(slider => {
            const key = slider.id.replace('slider-', '');
            slider.addEventListener('input', () => this.scheduleSet(key, this.debounceMs));
            slider.addEventListener('change', () => this.scheduleSet(key, 0));
        });
    }

    // Read + validate the current value of a property field; undefined = don't send
    readValue(key) {
        const info = this.currentModule?.propertiesInfos?.[key];
        const input = this.panel.querySelector(`#prop-${CSS.escape(key)}`);
        if (!info || !input) return undefined;

        const clamp = (v) => {
            if (info.min !== undefined && info.min !== '' && v < Number(info.min)) v = Number(info.min);
            if (info.max !== undefined && info.max !== '' && v > Number(info.max)) v = Number(info.max);
            return v;
        };

        switch (info.type) {
            case 'integer':
            case 'int': {
                if (input.value.trim() === '') return undefined;   // mid-edit
                const v = parseInt(input.value, 10);
                return Number.isFinite(v) ? clamp(v) : undefined;
            }
            case 'double':
            case 'float': {
                if (/^[-+.]?$|[eE.]$/.test(input.value.trim())) return undefined;  // "-", ".", "1." ...
                const v = parseFloat(input.value);
                return Number.isFinite(v) ? clamp(v) : undefined;
            }
            case 'boolean':
            case 'bool':
                return input.checked;
            default:
                return input.value;
        }
    }

    scheduleSet(key, delay) {
        const slider = this.panel.querySelector(`#slider-${CSS.escape(key)}`);
        const input = this.panel.querySelector(`#prop-${CSS.escape(key)}`);
        // keep slider and number box in sync immediately (visual only)
        if (slider && input && document.activeElement === slider) input.value = slider.value;
        else if (slider && input && input.value !== '') slider.value = input.value;

        clearTimeout(this.timers.get(key));
        this.setStatus(key, 'pending');
        this.timers.set(key, setTimeout(() => {
            this.timers.delete(key);
            const value = this.readValue(key);
            if (value === undefined) { this.setStatus(key, ''); return; }
            this.send(this.currentModule, key, value);
        }, delay));
    }

    // Serialize per property: only one request in flight, newest value wins.
    async send(module, key, value) {
        if (!module) return;
        const qkey = `${module.id}\u0000${key}`;
        if (this.inflight.get(qkey)) {
            this.queued.set(qkey, { module, key, value });
            return;
        }
        if (module.properties && module.properties[key] === value) {
            this.setStatus(key, 'ok', module);
            return;
        }
        this.inflight.set(qkey, true);
        try {
            await this.app.api.setModuleProperties(module.id, { [key]: value });
            if (module.properties) module.properties[key] = value;
            this.setStatus(key, 'ok', module);
            if (module === this.currentModule) this.applyVisibility();
            clearTimeout(this.refreshTimer);
            this.refreshTimer = setTimeout(() => this.refreshValues(), 150);
        } catch (error) {
            this.setStatus(key, 'error', module);
            this.app.ui.showToast(`Failed to set ${key}: ${error.message}`, 'error');
        } finally {
            this.inflight.delete(qkey);
            const next = this.queued.get(qkey);
            if (next) {
                this.queued.delete(qkey);
                this.send(next.module, next.key, next.value);
            }
        }
    }

    // Send any debounced edits before switching modules
    flushPending() {
        if (!this.currentModule || !this.panel) return;
        for (const [key, timer] of this.timers) {
            clearTimeout(timer);
            const value = this.readValue(key);
            if (value !== undefined) this.send(this.currentModule, key, value);
        }
        this.timers.clear();
    }

    setStatus(key, state, module = this.currentModule) {
        if (module !== this.currentModule || !this.panel) return;
        const el = this.panel.querySelector(`[data-status="${CSS.escape(key)}"]`);
        if (!el) return;
        el.dataset.state = state;
        el.title = { pending: 'Applying…', ok: 'Applied', error: 'Failed to apply' }[state] || '';
        if (state === 'ok') {
            clearTimeout(el._fade);
            el._fade = setTimeout(() => { if (el.dataset.state === 'ok') el.dataset.state = ''; }, 1200);
        }
    }
}
