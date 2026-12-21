// Displays area: live panels for the ImageDisplay modules whose 'target' is
// browser or both, below the pipeline canvas. Each panel is an MJPEG stream
// of the image the display receives (/pipeline/stream, the same as Preview).
// The area can be folded and its height dragged; panels go fullscreen.

const STREAM_MAX = 1920;   // px, longest side sent by the server
const STREAM_DELAY = 15;   // ms between images at most (the server sends only new images)
const STREAM_QUALITY = 90; // JPEG quality: ~2.5x smaller than 100, no visible loss
const FOLD_KEY = 'mantle.displaysFolded';
const HEIGHT_KEY = 'mantle.displaysHeight';

export class DisplaysArea {
    constructor(app) {
        this.app = app;
        this.el = document.getElementById('displays');
        this.list = document.getElementById('displays-list');
        this.title = document.getElementById('displays-title');
        this.container = document.querySelector('.canvas-container');
        this.minimap = document.getElementById('minimap');
        this.transport = document.getElementById('transport');
        this.panels = new Map();   // module id -> { el, img, name }
        this.running = false;
        this.folded = localStorage.getItem(FOLD_KEY) === '1';
        const h = parseInt(localStorage.getItem(HEIGHT_KEY), 10);
        if (h > 0) this.list.style.height = `${h}px`;
        this.bind();
        this.render();
    }

    bind() {
        document.getElementById('displays-fold').addEventListener('click', () => {
            this.folded = !this.folded;
            localStorage.setItem(FOLD_KEY, this.folded ? '1' : '0');
            this.render();
        });
        // drag the top edge to change the height
        const grip = document.getElementById('displays-grip');
        grip.addEventListener('mousedown', (e) => {
            e.preventDefault();
            const y0 = e.clientY, h0 = this.list.offsetHeight;
            const max = this.container.clientHeight - 120;
            const move = (ev) => {
                const h = Math.max(80, Math.min(max, h0 + y0 - ev.clientY));
                this.list.style.height = `${h}px`;
            };
            const up = () => {
                document.removeEventListener('mousemove', move);
                document.removeEventListener('mouseup', up);
                localStorage.setItem(HEIGHT_KEY, String(this.list.offsetHeight));
            };
            document.addEventListener('mousemove', move);
            document.addEventListener('mouseup', up);
        });
        // keep the minimap above the bottom bars
        if (typeof ResizeObserver !== 'undefined') {
            const ro = new ResizeObserver(() => this.placeMinimap());
            ro.observe(this.el);
            ro.observe(this.transport);
        }
    }

    // modules: /pipeline/status 'modules' (id -> module); called on every status poll
    update(modules, running) {
        const want = new Map();
        for (const [id, m] of Object.entries(modules || {})) {
            if (m.name !== 'ImageDisplay') continue;
            const target = m.properties?.target || 'window';
            if (target === 'window') continue;
            want.set(id, m.properties?.name || id);
        }
        const restarted = running && !this.running;
        this.running = running;
        for (const [id, p] of this.panels) {
            if (!want.has(id)) {
                this.stop(p);
                p.el.remove();
                this.panels.delete(id);
            }
        }
        for (const [id, name] of want) {
            let p = this.panels.get(id);
            if (!p) {
                p = this.createPanel(id);
                this.panels.set(id, p);
            }
            if (p.name !== name) {
                p.name = name;
                p.label.textContent = name;
                p.label.title = `${name} (${id})`;
            }
            // (re)connect only when needed: a new src restarts the MJPEG stream
            if (!running) this.stop(p);
            else if (restarted || !p.img.src) this.connect(id, p);
        }
        this.render();
    }

    createPanel(id) {
        const el = document.createElement('div');
        el.className = 'display-panel';
        el.innerHTML = `
            <div class="display-panel-header">
                <span class="display-panel-name"></span>
                <button type="button" class="btn-icon" data-act="select" title="Select the module (properties)">
                    <svg width="14" height="14" viewBox="0 0 16 16" fill="currentColor"><path d="M2 3h12v2H2zm0 4h12v2H2zm0 4h8v2H2z"/></svg>
                </button>
                <button type="button" class="btn-icon" data-act="full" title="Fullscreen (Esc to leave)">
                    <svg width="14" height="14" viewBox="0 0 16 16" fill="currentColor"><path d="M2 2h5v2H4v3H2zm7 0h5v5h-2V4H9zM2 9h2v3h3v2H2zm10 0h2v5H9v-2h3z"/></svg>
                </button>
            </div>
            <div class="display-panel-body">
                <img alt="">
                <p class="display-panel-empty">Start the pipeline to see the image</p>
            </div>`;
        const p = {
            el,
            img: el.querySelector('img'),
            label: el.querySelector('.display-panel-name'),
            empty: el.querySelector('.display-panel-empty'),
            name: null,
        };
        // buttons don't keep the focus: Space stays pause/play, arrows stay frame steps
        el.querySelectorAll('button').forEach(btn => btn.addEventListener('mousedown', (e) => e.preventDefault()));
        p.img.addEventListener('load', () => { p.empty.style.display = 'none'; });
        p.img.addEventListener('error', () => { p.img.removeAttribute('src'); });   // reconnects on the next poll
        el.querySelector('[data-act=full]').addEventListener('click', () => {
            const body = el.querySelector('.display-panel-body');
            if (document.fullscreenElement) document.exitFullscreen();
            else body.requestFullscreen?.();
        });
        el.querySelector('[data-act=select]').addEventListener('click', () => this.app.selectModule?.(id));
        el.querySelector('.display-panel-body').addEventListener('dblclick', () => {
            const body = el.querySelector('.display-panel-body');
            if (document.fullscreenElement) document.exitFullscreen();
            else body.requestFullscreen?.();
        });
        this.list.appendChild(el);
        return p;
    }

    connect(id, p) {
        p.img.src = this.app.api.getStreamURL(id, STREAM_MAX, STREAM_DELAY, STREAM_QUALITY);
    }

    stop(p) {
        if (p.img.src) p.img.removeAttribute('src');
        p.empty.style.display = '';
    }

    render() {
        const n = this.panels.size;
        this.el.hidden = n === 0;
        this.el.classList.toggle('folded', this.folded);
        this.title.textContent = n === 1 ? 'Display' : `Displays (${n})`;
        const fold = document.getElementById('displays-fold');
        fold.title = this.folded ? 'Show the displays' : 'Hide the displays (more room for the pipeline)';
        // folded: no streams (no server work, no bandwidth)
        for (const [id, p] of this.panels) {
            if (this.folded) this.stop(p);
            else if (this.running && !p.img.src) this.connect(id, p);
        }
        this.placeMinimap();
    }

    placeMinimap() {
        if (!this.minimap) return;
        const below = (this.el.hidden ? 0 : this.el.offsetHeight) + (this.transport.hidden ? 0 : this.transport.offsetHeight);
        this.minimap.style.bottom = `calc(1rem + ${below}px)`;
    }
}
