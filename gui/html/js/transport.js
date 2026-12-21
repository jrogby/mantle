// Transport bar: play/pause, frame step, jump to a time or frame, in/out
// points and record for video file sources (hidden for cameras and images).
//
// The server does the work (/pipeline/transport): seeks are frame exact, and
// a VideoWriter that records while a range is set records the in -> out frames.

const POLL_VISIBLE = 250;   // ms between state polls while a video is shown
const POLL_HIDDEN = 1000;   // ... while the pipeline has no video file source

export class TransportBar {
    constructor(app) {
        this.app = app;
        this.api = app.api;
        this.el = document.getElementById('transport');
        this.container = document.querySelector('.canvas-container');
        this.state = null;      // last /pipeline/transport answer
        this.source = null;     // id of the Video module the bar controls
        this.dragging = false;
        this.seekBusy = false;  // one seek in flight; the latest target waits
        this.pendingSeek = 0;
        this.editingTime = false;
        this.bind();
        this.poll();
    }

    $(id) { return document.getElementById(id); }

    bind() {
        // buttons don't keep the focus: Space stays play/pause, arrows stay frame steps
        this.el.querySelectorAll('button').forEach(b => b.addEventListener('mousedown', (e) => e.preventDefault()));
        this.$('tr-start').addEventListener('click', () => this.toStart());
        this.$('tr-back').addEventListener('click', (e) => this.step(e.shiftKey ? -this.second() : -1));
        this.$('tr-play').addEventListener('click', () => this.playPause());
        this.$('tr-fwd').addEventListener('click', (e) => this.step(e.shiftKey ? this.second() : 1));
        this.$('tr-end').addEventListener('click', () => this.toEnd());
        this.$('tr-in').addEventListener('click', () => this.mark('in'));
        this.$('tr-out').addEventListener('click', () => this.mark('out'));
        this.$('tr-clear').addEventListener('click', () => this.mark('clear'));
        this.$('tr-rec').addEventListener('click', () => this.toggleRecord());
        this.$('tr-source').addEventListener('change', (e) => { this.source = e.target.value; this.render(); });

        const time = this.$('tr-time');
        time.addEventListener('focus', () => { this.editingTime = true; time.select(); });
        time.addEventListener('blur', () => { this.editingTime = false; this.render(); });
        time.addEventListener('keydown', (e) => {
            if (e.key === 'Enter') {
                const n = this.parseTime(time.value);
                if (n) this.seek(n);
                else this.app.ui.showToast('Time as 1:23.45 or 83.4 (seconds), frame as #2075', 'warning');
                time.blur();
            } else if (e.key === 'Escape') {
                time.blur();
            }
        });

        const line = this.$('tr-timeline');
        const at = (e) => {
            const r = line.getBoundingClientRect();
            const f = Math.min(1, Math.max(0, (e.clientX - r.left) / r.width));
            return 1 + Math.round(f * Math.max(0, this.video().frames - 1));
        };
        line.addEventListener('pointerdown', (e) => {
            if (!this.canSeek()) return;
            line.setPointerCapture(e.pointerId);
            this.dragging = true;
            this.pauseFirst().then(() => this.seek(at(e), true));
        });
        line.addEventListener('pointermove', (e) => {
            const v = this.video();
            if (v && v.frames > 0) {
                const n = at(e);
                line.title = `${this.formatTime(n)} · frame ${n}`;
            }
            if (this.dragging) this.seek(at(e), true);
        });
        const end = (e) => {
            if (!this.dragging) return;
            this.dragging = false;
            this.seek(at(e));
        };
        line.addEventListener('pointerup', end);
        line.addEventListener('pointercancel', end);
    }

    // keyboard shortcuts (app.js calls this before its own; true = handled)
    handleKey(e) {
        if (!this.visible() || e.metaKey || e.ctrlKey || e.altKey) return false;
        const k = e.key;
        // , and . step like Left and Right (by key position: Shift may change the character)
        const back = k === 'ArrowLeft' || e.code === 'Comma', fwd = k === 'ArrowRight' || e.code === 'Period';
        if (back || fwd) {
            this.step((back ? -1 : 1) * (e.shiftKey ? this.second() : 1));
        } else if (k === 'Home') this.toStart();
        else if (k === 'End') this.toEnd();
        else if (k === 'i' || k === 'I') this.mark('in');
        else if (k === 'o' || k === 'O') this.mark('out');
        else return false;
        e.preventDefault();
        return true;
    }

    // ---- state -------------------------------------------------------------

    async poll() {
        try {
            const st = await this.api.getTransport();
            this.state = st;
            this.render();
        } catch (error) {
            this.state = null;
            this.render();
        } finally {
            setTimeout(() => this.poll(), this.visible() ? POLL_VISIBLE : POLL_HIDDEN);
        }
    }

    videos() { return (this.state?.videos || []).filter(v => v.open); }

    video() {
        const list = this.videos();
        return list.find(v => v.id === this.source) || list[0] || null;
    }

    visible() { return !!this.video(); }

    second() { return Math.max(1, Math.round(this.video()?.fps || 25)); }

    // seek/step are refused while a recording runs (it plays every frame in order)
    canSeek() {
        const v = this.video();
        return !!v && !v.exporting;
    }

    // ---- actions -----------------------------------------------------------

    async command(params) {
        const v = this.video();
        if (!v) return null;
        try {
            const res = await this.api.transport(v.id, params);
            if (!res.success) this.app.ui.showToast(res.message, 'warning');
            return res;
        } catch (error) {
            this.app.ui.showToast('Transport: ' + error.message, 'error');
            return null;
        }
    }

    // frame stepping and seeking hold the picture: pause a playing pipeline first
    async pauseFirst() {
        if (this.app.isRunning && !this.app.isPaused) {
            const res = await this.api.pausePipeline('on');
            this.app.isPaused = res.message === 'paused';
            this.app.ui.updateStatus(this.app.isRunning, this.app.isPaused);
        }
    }

    async ensureRunning() {
        if (!this.app.isRunning) await this.app.startPipeline();
    }

    // seek to frame n; while dragging only the latest target is sent
    async seek(n, live = false) {
        if (!this.canSeek()) return;
        this.showFrame(n);
        this.pendingSeek = n;
        if (this.seekBusy) return;
        this.seekBusy = true;
        try {
            await this.ensureRunning();
            if (!live) await this.pauseFirst();
            while (this.pendingSeek) {
                const target = this.pendingSeek;
                this.pendingSeek = 0;
                await this.command({ cmd: 'seek', frame: target });
            }
        } finally {
            this.seekBusy = false;
        }
    }

    async step(delta) {
        if (!this.canSeek()) return;
        await this.ensureRunning();
        await this.pauseFirst();
        const v = this.video();
        if (v) this.showFrame(Math.min(Math.max(1, v.frame + delta), v.frames || Infinity));
        await this.command({ cmd: 'step', delta });
    }

    toStart() {
        const v = this.video();
        if (!v) return;
        // first press: the in point; at the in point already: the first frame
        this.seek(v.in > 0 && v.frame !== v.in ? v.in : 1);
    }

    toEnd() {
        const v = this.video();
        if (!v || !v.frames) return;
        this.seek(v.out > 0 && v.frame !== v.out ? v.out : v.frames);
    }

    async playPause() {
        const v = this.video();
        if (!this.app.isRunning) {
            await this.app.startPipeline();
            if (this.app.isPaused) await this.app.togglePause();
            return;
        }
        // played to the end (no loop): again from the in point
        if (v && v.ended && !v.exporting) {
            await this.command({ cmd: 'seek', frame: v.in > 0 ? v.in : 1 });
            if (this.app.isPaused) await this.app.togglePause();
            return;
        }
        await this.app.togglePause();
    }

    async mark(which) {
        if (!this.canSeek()) return;
        const res = await this.command({ cmd: which });
        if (res?.success) {
            const v = this.video();
            const msg = which === 'clear' ? 'In/out points cleared'
                : `${which === 'in' ? 'In' : 'Out'} point at frame ${v?.frame} (${this.formatTime(v?.frame || 1)})`;
            this.app.ui.showToast(msg, 'info');
        }
    }

    writers() {
        return (this.app.canvas?.nodes || []).filter(n => n.name === 'VideoWriter');
    }

    async toggleRecord() {
        const ws = this.writers();
        if (!ws.length) {
            this.app.ui.showToast('Add a VideoWriter (connected to the result) to record', 'warning');
            return;
        }
        const on = !this.state?.recording;
        try {
            for (const w of ws) await this.api.setModuleProperties(w.id, { record: on });
        } catch (error) {
            this.app.ui.showToast('Failed to set record: ' + error.message, 'error');
            return;
        }
        const v = this.video();
        let msg = on ? 'Recording armed' : 'Recording off';
        if (on && v && (v.in > 0 || v.out > 0)) msg += ` - press play to record frames ${v.in || 1} to ${v.out || v.frames}`;
        else if (on && this.app.isPaused) msg += ' - press play to record from here';
        this.app.ui.showToast(msg, on ? 'warning' : 'info');
        await this.app.updateStatus();
    }

    // ---- display -----------------------------------------------------------

    formatTime(n) {
        const v = this.video();
        const fps = v?.fps > 0 ? v.fps : 25;
        const t = Math.max(0, (n - 1) / fps);
        const h = Math.floor(t / 3600), m = Math.floor((t % 3600) / 60), s = t % 60;
        const ss = s.toFixed(2).padStart(5, '0');
        return h > 0 ? `${h}:${String(m).padStart(2, '0')}:${ss}` : `${String(m).padStart(2, '0')}:${ss}`;
    }

    // "1:23.45", "83.4" (seconds), "#2075" or "f2075" (frame) -> frame number
    parseTime(text) {
        const v = this.video();
        if (!v) return 0;
        const s = text.trim();
        let n = 0;
        const fm = s.match(/^[#fF]\s*(\d+)$/);
        if (fm) n = parseInt(fm[1], 10);
        else if (/^\d+(:\d+){0,2}(\.\d*)?$/.test(s)) {
            const t = s.split(':').reduce((acc, p) => acc * 60 + parseFloat(p), 0);
            n = 1 + Math.round(t * (v.fps > 0 ? v.fps : 25));
        } else return 0;
        return Math.max(1, v.frames > 0 ? Math.min(n, v.frames) : n);
    }

    frac(n) {
        const v = this.video();
        return v && v.frames > 1 ? (n - 1) / (v.frames - 1) : 0;
    }

    showFrame(n) {
        this.$('tr-head').style.left = `${this.frac(n) * 100}%`;
        if (!this.editingTime) this.$('tr-time').value = this.formatTime(n);
        const v = this.video();
        this.$('tr-frame').textContent = `${n} / ${v?.frames || '?'}`;
    }

    render() {
        const list = this.videos();
        const v = this.video();
        const show = !!v;
        this.el.hidden = !show;
        this.container.classList.toggle('has-transport', show);
        if (!show) return;

        // source selector only when there are several video files
        const sel = this.$('tr-source');
        sel.hidden = list.length < 2;
        const ids = list.map(x => x.id).join(',');
        if (sel.dataset.ids !== ids) {
            sel.innerHTML = list.map(x => `<option value="${x.id}">${x.id}</option>`).join('');
            sel.dataset.ids = ids;
        }
        sel.value = v.id;
        this.source = v.id;

        if (!this.dragging && !this.seekBusy) this.showFrame(Math.max(1, v.frame));

        // in/out range on the timeline
        const range = this.$('tr-range');
        const ranged = v.in > 0 || v.out > 0;
        range.hidden = !ranged;
        if (ranged) {
            const a = this.frac(v.in > 0 ? v.in : 1), b = this.frac(v.out > 0 ? v.out : v.frames);
            range.style.left = `${a * 100}%`;
            range.style.width = `${Math.max(0.3, (b - a) * 100)}%`;
        }
        this.$('tr-in').classList.toggle('set', v.in > 0);
        this.$('tr-out').classList.toggle('set', v.out > 0);
        this.$('tr-in').title = `Set the in point at the shown frame (I)${v.in > 0 ? ` - now frame ${v.in}, ${this.formatTime(v.in)}` : ''}`;
        this.$('tr-out').title = `Set the out point at the shown frame (O)${v.out > 0 ? ` - now frame ${v.out}, ${this.formatTime(v.out)}` : ''}`;
        this.$('tr-clear').disabled = !ranged;

        // play/pause icon follows the pipeline
        const playing = this.app.isRunning && !this.app.isPaused && !v.ended;
        this.$('tr-play').classList.toggle('playing', playing);
        this.$('tr-play').title = playing ? 'Pause (Space)' : (v.ended ? 'Play again from the in point (Space)' : 'Play (Space)');

        // recording
        const rec = !!this.state.recording;
        const recBtn = this.$('tr-rec');
        recBtn.classList.toggle('armed', rec);
        recBtn.classList.toggle('running', rec && !!v.exporting);
        recBtn.hidden = this.writers().length === 0;
        recBtn.title = rec
            ? (v.exporting ? 'Recording every frame in order - click to stop' : 'Recording armed: press play to record' + (ranged ? ' the in -> out range' : ''))
            : 'Arm recording (VideoWriter): play then records' + (ranged ? ' the in -> out range, frame exact' : ' from the shown frame');

        // seeking is off while a recording plays every frame in order
        const lock = !!v.exporting;
        for (const id of ['tr-start', 'tr-back', 'tr-fwd', 'tr-end', 'tr-in', 'tr-out', 'tr-time']) this.$(id).disabled = lock;
        if (lock) this.$('tr-clear').disabled = true;
        this.el.classList.toggle('locked', lock);
    }
}
