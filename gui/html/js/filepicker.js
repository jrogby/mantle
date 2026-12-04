// File picking for path properties (video, image, model files).
//
// A browser never exposes the real path of a picked or dropped file, so:
//   browse -> a dialog listing the mantle server's filesystem (/fs/list); the
//             chosen file is used in place, nothing is copied
//   drop   -> the original file is located on disk by name + size
//             (/fs/locate, Spotlight on macOS) and used in place; only if it
//             cannot be found is it uploaded to a cache outside the project

const KIND_LABEL = { video: 'video', image: 'image', media: 'video or image', model: 'model', '': 'file' };
const START_DIR = { video: 'media', image: 'media', media: 'media', model: 'data/models', '': '.' };

export class FilePicker {
    constructor(app) {
        this.app = app;
    }

    // Which kind of file a property takes; null = not a file property.
    static kindFor(moduleName, key) {
        if (key === 'filename') {
            if (moduleName === 'Video') return 'video';
            if (moduleName === 'Image') return 'image';
            if (moduleName === 'VideoWriter') return null;   // output file: typed path
            return 'media';
        }
        if (key === 'source_image') return 'image';
        if (/cascade/.test(key)) return 'model';
        if (/^(model|recognizer)$|_model$|_detector$/.test(key)) return 'model';
        if (/file|path/.test(key)) return '';
        return null;
    }

    static formatSize(n) {
        if (n >= 1 << 30) return (n / (1 << 30)).toFixed(1) + ' GB';
        if (n >= 1 << 20) return (n / (1 << 20)).toFixed(1) + ' MB';
        if (n >= 1 << 10) return Math.round(n / (1 << 10)) + ' KB';
        return n + ' B';
    }

    // Resolve a dropped File to a path on the server: the original file if it
    // can be found, else an uploaded copy in the cache. -> { path, copied }
    async resolveDrop(file) {
        try {
            const q = `/fs/locate?name=${encodeURIComponent(file.name)}&size=${file.size}`;
            const data = await this.app.api.request(q);
            const matches = data.matches || [];
            if (matches.length) return { path: data.path || matches[0], copied: false, ambiguous: matches.length > 1 };
        } catch (e) { /* fall back to upload */ }
        return { path: await this.upload(file), copied: true };
    }

    // Upload a dropped File; resolves to the server-side path.
    async upload(file) {
        const url = `${this.app.api.baseURL}/fs/upload?name=${encodeURIComponent(file.name)}`;
        const res = await fetch(url, { method: 'POST', body: file, headers: { 'X-MANTLE-Upload': '1' } });
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        const data = await res.json();
        if (!data.success) throw new Error(data.message || 'upload failed');
        return data.path;
    }

    // Show the browse dialog; resolves to the chosen path, or null if cancelled.
    browse(kind, current) {
        const ui = this.app.ui;
        const el = ui.elements;
        return new Promise((resolve) => {
            let done = false;
            let selected = null;
            const finish = (value) => {
                if (done) return;
                done = true;
                ui.hideModal();
                resolve(value);
            };

            el.modalTitle.textContent = `Choose ${KIND_LABEL[kind] || 'file'}`;
            el.modalBody.innerHTML = `
                <div class="fp-bar">
                    <button type="button" class="btn btn-secondary fp-up" title="Parent folder">↑</button>
                    <input type="text" class="form-control fp-path" spellcheck="false">
                </div>
                <div class="fp-shortcuts"></div>
                <div class="slot-list fp-list"></div>
                <p class="preset-hint fp-hint">Double-click a file to choose it. You can also drop a file on the property field.</p>`;
            const pathInput = el.modalBody.querySelector('.fp-path');
            const list = el.modalBody.querySelector('.fp-list');
            const upBtn = el.modalBody.querySelector('.fp-up');
            const shortcuts = el.modalBody.querySelector('.fp-shortcuts');
            let parent = null;

            [['Project', '.'], ['media', 'media'], ['models', 'data/models'], ['Home', '~'], ['Downloads', '~/Downloads'], ['Desktop', '~/Desktop']]
                .forEach(([label, path]) => {
                    const b = document.createElement('button');
                    b.type = 'button';
                    b.className = 'preset-category';
                    b.textContent = label;
                    b.addEventListener('click', () => load(path));
                    shortcuts.appendChild(b);
                });

            const load = async (path) => {
                selected = null;
                list.innerHTML = '<div class="slot-item">Loading…</div>';
                try {
                    const data = await this.app.api.request(
                        `/fs/list?path=${encodeURIComponent(path)}&kind=${encodeURIComponent(kind)}`);
                    if (!data.success) throw new Error(data.message);
                    pathInput.value = data.path;
                    parent = data.parent || null;
                    upBtn.disabled = !parent;
                    list.innerHTML = '';
                    if (data.entries.length === 0)
                        list.innerHTML = `<div class="slot-item empty">No folders or ${KIND_LABEL[kind] || ''} files here</div>`;
                    data.entries.forEach(e => {
                        const item = document.createElement('div');
                        item.className = 'slot-item fp-item' + (e.dir ? ' fp-dir' : '');
                        const name = document.createElement('span');
                        name.className = 'fp-name';
                        name.textContent = (e.dir ? '📁 ' : '') + e.name;
                        item.appendChild(name);
                        if (!e.dir) {
                            const size = document.createElement('span');
                            size.className = 'fp-size';
                            size.textContent = FilePicker.formatSize(e.size);
                            item.appendChild(size);
                        }
                        const fullPath = data.path.replace(/\/$/, '') + '/' + e.name;
                        if (e.dir) {
                            item.addEventListener('click', () => load(fullPath));
                        } else {
                            item.addEventListener('click', () => {
                                list.querySelectorAll('.selected').forEach(i => i.classList.remove('selected'));
                                item.classList.add('selected');
                                selected = e.path;
                            });
                            item.addEventListener('dblclick', () => finish(e.path));
                        }
                        list.appendChild(item);
                    });
                } catch (error) {
                    list.innerHTML = '';
                    const msg = document.createElement('div');
                    msg.className = 'slot-item empty';
                    msg.textContent = `Cannot open ${path}: ${error.message}`;
                    list.appendChild(msg);
                }
            };

            upBtn.addEventListener('click', () => { if (parent) load(parent); });
            pathInput.addEventListener('keydown', (e) => {
                if (e.key === 'Enter') { e.preventDefault(); load(pathInput.value.trim() || '.'); }
            });

            el.modalConfirm.textContent = 'Choose';
            el.modalConfirm.onclick = () => { if (selected) finish(selected); };
            el.modalCancel.onclick = () => finish(null);
            el.modalClose.onclick = () => finish(null);
            el.modal.style.display = 'flex';

            // start in the current value's folder, else the usual place for this kind
            const cur = (current || '').trim();
            load(cur && !cur.includes('%') ? cur : START_DIR[kind] || '.')
                .then(() => { if (cur && list.querySelector('.fp-item') == null) load(START_DIR[kind] || '.'); });
        });
    }
}
