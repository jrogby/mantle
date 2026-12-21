// API Module - Handles all communication with MANTLE backend

export class API {
    constructor() {
        this.baseURL = this.getBaseURL();
    }

    getBaseURL() {
        return location.href.split('/', 3).join('/');
    }

    async request(endpoint) {
        try {
            const response = await fetch(`${this.baseURL}${endpoint}`);
            if (!response.ok) {
                throw new Error(`HTTP ${response.status}: ${response.statusText}`);
            }
            return await response.json();
        } catch (error) {
            console.error(`API request failed: ${endpoint}`, error);
            throw error;
        }
    }

    // Factory endpoints
    async getModuleList() {
        return await this.request('/factory/list');
    }

    // Pipeline endpoints
    async getPipelineStatus() {
        return await this.request('/pipeline/status');
    }

    async startPipeline() {
        return await this.request('/pipeline/start');
    }

    // state: 'on' | 'off' | 'toggle'
    async pausePipeline(state = 'toggle') {
        return await this.request(`/pipeline/pause?state=${state}`);
    }

    // video file sources: state, or a command (cmd=seek&frame=N, step&delta=D, in, out, clear)
    async getTransport() {
        return await this.request('/pipeline/transport');
    }

    async transport(moduleId, params) {
        const q = new URLSearchParams({ objectname: moduleId, ...params });
        return await this.request(`/pipeline/transport?${q.toString()}`);
    }

    async stopPipeline() {
        return await this.request('/pipeline/stop');
    }

    async getStats() {
        return await this.request('/pipeline/stats');
    }

    async createModule(moduleName) {
        return await this.request(`/pipeline/create?objectname=${encodeURIComponent(moduleName)}`);
    }

    async deleteModule(moduleId) {
        return await this.request(`/pipeline/remove?objectname=${encodeURIComponent(moduleId)}`);
    }

    async setModuleProperties(moduleId, properties) {
        const params = new URLSearchParams({ objectname: moduleId });
        for (const [key, value] of Object.entries(properties)) {
            params.append('name', key);
            params.append('value', String(value));
        }
        return await this.request(`/pipeline/set?${params.toString()}`);
    }

    // one property (name) or every property of the module back to its default
    async resetModuleProperties(moduleId, name) {
        const params = new URLSearchParams({ objectname: moduleId });
        if (name) params.append('name', name);
        return await this.request(`/pipeline/reset?${params.toString()}`);
    }

    async connect(outputModule, outputIdx, inputModule, inputIdx) {
        const params = new URLSearchParams({
            out: outputModule,
            outidx: outputIdx,
            in: inputModule,
            inidx: inputIdx
        });
        return await this.request(`/pipeline/connect?${params.toString()}`);
    }

    // Disconnect whatever feeds input `inputIdx` of `inputModule`
    async disconnect(inputModule, inputIdx) {
        const params = new URLSearchParams({ out: 'NULL', in: inputModule, inidx: inputIdx });
        return await this.request(`/pipeline/connect?${params.toString()}`);
    }

    // Slot management
    async getSlots() {
        const data = await this.request('/pipeline/slot/refresh');
        // The slot API returns a simple structure, let's parse it
        if (data && data.slots) {
            // server slots are 1-based; lastmod = 0 means empty
            return data.slots.map((slot, idx) => ({ id: idx + 1, lastmod: slot.lastmod || 0 }));
        }
        // Fallback to empty array
        return [];
    }

    async loadSlot(slotIdx) {
        return await this.request(`/pipeline/slot/load?idx=${slotIdx}`);
    }

    async saveSlot(slotIdx) {
        return await this.request(`/pipeline/slot/save?idx=${slotIdx}`);
    }

    // Named presets (presets/*.txt)
    async getPresets() {
        const data = await this.request('/pipeline/preset/list');
        return (data && data.presets) ? data.presets : [];
    }

    // source: 'camera' or 'video', for presets that list it in 'sources'
    async loadPreset(name, source = null) {
        const query = source ? `&source=${source}` : '';
        return await this.request(`/pipeline/preset/load?name=${encodeURIComponent(name)}${query}`);
    }

    // Get stream URL for a module
    // max: longest side of the proxy the server sends (made on the GPU for GPU frames)
    // delay: ms between images (server default 100)
    // quality: JPEG quality (server default 100)
    getStreamURL(moduleId, max = 960, delay = 0, quality = 0) {
        const d = (delay > 0 ? `&delay=${delay}` : '') + (quality > 0 ? `&quality=${quality}` : '');
        return `${this.baseURL}/pipeline/stream?objectname=${encodeURIComponent(moduleId)}&max=${max}${d}#${Math.random()}`;
    }
}
