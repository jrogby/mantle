// Property Editor - Dynamic property form generation

export class PropertyEditor {
    constructor(app) {
        this.app = app;
        this.currentModule = null;
        this.panel = document.getElementById('properties-content');
    }

    show(node) {
        this.currentModule = node;
        this.render();
    }

    hide() {
        this.currentModule = null;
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
            </div>
            <form class="property-form">
        `;

        // Generate form fields for each property
        Object.entries(props).forEach(([key, info]) => {
            // Skip internal properties
            if (key === 'x' || key === 'y' || key === 'id') return;

            const value = values[key] !== undefined ? values[key] : info.default;
            const type = info.type || 'string';

            html += `<div class="form-group">`;
            html += `<label for="prop-${key}">${this.formatLabel(key)}</label>`;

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

            if (info.description) {
                html += `<small class="form-help">${info.description}</small>`;
            }

            // Add warning for critical file properties
            if ((key === 'filename' || key === 'file' || key === 'path') && (!value || value === '')) {
                html += `<small class="form-warning" style="color: #f48771;">⚠️ Required: Pipeline may crash if empty</small>`;
            }

            html += `</div>`;
        });

        html += `
                <div class="form-actions">
                    <button type="button" class="btn btn-primary" id="apply-properties">Apply</button>
                    <button type="button" class="btn" id="reset-properties">Reset</button>
                </div>
            </form>
        `;

        this.panel.innerHTML = html;
        this.setupEventListeners();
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
        // Check if it's a file path
        if (key.includes('file') || key.includes('path') || key.includes('filename')) {
            return `
                <div class="input-group">
                    <input
                        type="text"
                        id="prop-${key}"
                        name="${key}"
                        value="${value}"
                        class="form-control"
                    >
                    <button type="button" class="btn btn-icon" data-browse="${key}">
                        <svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor">
                            <path d="M9.828 3h3.982a2 2 0 0 1 1.992 2.181l-.637 7A2 2 0 0 1 13.174 14H2.825a2 2 0 0 1-1.991-1.819l-.637-7a1.99 1.99 0 0 1 .342-1.31L.5 3a2 2 0 0 1 2-2h3.672a2 2 0 0 1 1.414.586l.828.828A2 2 0 0 0 9.828 3zm-8.322.12C1.72 3.042 1.95 3 2.19 3h5.396l-.707-.707A1 1 0 0 0 6.172 2H2.5a1 1 0 0 0-1 .981l.006.139z"/>
                        </svg>
                    </button>
                </div>
            `;
        }

        return `
            <input
                type="text"
                id="prop-${key}"
                name="${key}"
                value="${value}"
                class="form-control"
            >
        `;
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
        const choices = info.choices || [];

        let html = `<select id="prop-${key}" name="${key}" class="form-control">`;

        choices.forEach(choice => {
            const selected = choice === value ? 'selected' : '';
            html += `<option value="${choice}" ${selected}>${choice}</option>`;
        });

        html += `</select>`;
        return html;
    }

    formatLabel(key) {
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

        // Browse buttons (placeholder)
        this.panel.querySelectorAll('[data-browse]').forEach(btn => {
            btn.addEventListener('click', () => {
                const key = btn.dataset.browse;
                const input = this.panel.querySelector(`#prop-${key}`);
                this.app.ui.showToast('File browser not implemented yet', 'info');
                // TODO: Implement file browser dialog
            });
        });

        // Apply button
        const applyBtn = this.panel.querySelector('#apply-properties');
        if (applyBtn) {
            applyBtn.addEventListener('click', () => {
                this.applyChanges();
            });
        }

        // Reset button
        const resetBtn = this.panel.querySelector('#reset-properties');
        if (resetBtn) {
            resetBtn.addEventListener('click', () => {
                this.render();
            });
        }

        // Auto-apply on Enter
        this.panel.querySelectorAll('.form-control').forEach(input => {
            input.addEventListener('keypress', (e) => {
                if (e.key === 'Enter') {
                    this.applyChanges();
                }
            });
        });
    }

    async applyChanges() {
        if (!this.currentModule) return;

        const form = this.panel.querySelector('.property-form');
        const formData = new FormData(form);
        const properties = {};

        // Collect all form values
        for (const [key, value] of formData.entries()) {
            const info = this.currentModule.propertiesInfos[key];
            if (!info) continue;

            // Convert value to appropriate type
            switch (info.type) {
                case 'integer':
                case 'int':
                    properties[key] = parseInt(value, 10);
                    break;

                case 'double':
                case 'float':
                    properties[key] = parseFloat(value);
                    break;

                case 'boolean':
                case 'bool':
                    properties[key] = value === 'on' || value === 'true';
                    break;

                default:
                    properties[key] = value;
            }
        }

        // Handle checkboxes (they don't appear in FormData when unchecked)
        this.panel.querySelectorAll('input[type="checkbox"]').forEach(checkbox => {
            if (!formData.has(checkbox.name)) {
                properties[checkbox.name] = false;
            }
        });

        try {
            await this.app.api.setModuleProperties(this.currentModule.id, properties);
            this.app.ui.showToast('Properties updated', 'success');

            // Update local node data
            Object.assign(this.currentModule.properties, properties);
        } catch (error) {
            this.app.ui.showToast('Failed to update properties: ' + error.message, 'error');
        }
    }
}
