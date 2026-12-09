// Canvas Module - Handles node rendering and interactions
import { portTypeInfo, imageHint } from './porttypes.js';

// module 'bypass' property (values arrive as strings from the server)
export function isBypassed(node) {
    const v = node?.properties?.bypass;
    return (node?.inputs || []).length > 0 && (v === true || v === 'true' || v === '1' || v === 1);
}

export class PipelineCanvas {
    constructor(canvas, app) {
        this.canvas = canvas;
        this.ctx = canvas.getContext('2d');
        this.app = app;

        this.nodes = [];
        this.connections = [];
        this.selectedNode = null;
        this.hoveredNode = null;
        this.draggedNode = null;
        this.connectingFrom = null;
        this.mousePos = { x: 0, y: 0 }; // Track mouse position for temporary connections
        this.hoveredConnection = null;  // wire under the mouse
        this.hoveredBadge = false;      // mouse over the wire's ✕ badge
        this.selectedConnection = null; // wire selected for Delete/Backspace

        this.offset = { x: 0, y: 0 };
        this.zoom = 1.0;
        // one mode: drag a node to move it, drag empty space to pan
        this.isPanning = false;
        this.panMoved = false;
        this.pendingPos = new Map();   // id -> {x, y, t}: dropped, not yet confirmed by the server
        this.panStart = { x: 0, y: 0 };

        this.minimap = document.getElementById('minimap-canvas');
        this.miniCtx = this.minimap ? this.minimap.getContext('2d') : null;
        this.miniView = null;   // last minimap transform (for clicks)

        this.resizeCanvas();
        this.setupEventListeners();
        this.setupMinimap();
        this.startRenderLoop();
    }

    resizeCanvas() {
        // Get the display size of the canvas
        const rect = this.canvas.getBoundingClientRect();
        const dpr = window.devicePixelRatio || 1;

        // Set the canvas internal size to match display size (accounting for device pixel ratio)
        this.canvas.width = rect.width * dpr;
        this.canvas.height = rect.height * dpr;

        // Store the display size for coordinate conversion
        this.displayWidth = rect.width;
        this.displayHeight = rect.height;
        this.dpr = dpr;

        // We need to reapply the transform after resizing
        // The render loop will handle drawing
    }

    setupEventListeners() {
        // Mouse events
        this.canvas.addEventListener('mousedown', (e) => this.onMouseDown(e));
        // move/up on window so a drag that leaves the canvas still ends cleanly
        window.addEventListener('mousemove', (e) => this.onMouseMove(this.localEvent(e)));
        window.addEventListener('mouseup', (e) => this.onMouseUp(this.localEvent(e)));
        this.canvas.addEventListener('wheel', (e) => this.onWheel(e));
        this.canvas.addEventListener('dblclick', (e) => this.onDoubleClick(e));
        this.canvas.addEventListener('contextmenu', (e) => this.onContextMenu(e));

        // Drag and drop for creating modules
        this.canvas.addEventListener('dragover', (e) => {
            e.preventDefault();
            e.dataTransfer.dropEffect = 'copy';
        });

        this.canvas.addEventListener('drop', (e) => {
            e.preventDefault();
            const moduleName = e.dataTransfer.getData('text/plain');
            if (moduleName) {
                const pos = this.screenToWorld(e.offsetX, e.offsetY);
                this.app.createModule(moduleName, Math.round(pos.x), Math.round(pos.y));
            }
        });

        // Handle any size change of the canvas element (window resize, folding side panels, ...)
        if (typeof ResizeObserver !== 'undefined') {
            new ResizeObserver(() => this.resizeCanvas()).observe(this.canvas);
        } else {
            window.addEventListener('resize', () => this.resizeCanvas());
        }
    }

    // mouse event -> { offsetX, offsetY, onCanvas } relative to the canvas
    localEvent(e) {
        const r = this.canvas.getBoundingClientRect();
        const x = e.clientX - r.left, y = e.clientY - r.top;
        return { offsetX: x, offsetY: y, button: e.button,
                 onCanvas: e.target === this.canvas };
    }

    screenToWorld(screenX, screenY) {
        return {
            x: (screenX - this.offset.x) / this.zoom,
            y: (screenY - this.offset.y) / this.zoom
        };
    }

    worldToScreen(worldX, worldY) {
        return {
            x: worldX * this.zoom + this.offset.x,
            y: worldY * this.zoom + this.offset.y
        };
    }

    onMouseDown(e) {
        if (e.button !== 0) return;
        e.preventDefault();   // no text selection while dragging
        const pos = this.screenToWorld(e.offsetX, e.offsetY);

        // Check if clicking on an IO port (for connections)
        const ioHit = this.hitTestIO(pos.x, pos.y);
        if (ioHit) {
            this.selectedConnection = null;
            // Dragging from a connected input picks up its wire (drop elsewhere = move, empty = disconnect)
            if (ioHit.type === 'input') {
                const existing = this.connections.find(c => c.to === ioHit.node.id && c.toIdx === ioHit.index);
                const fromNode = existing && this.nodes.find(n => n.id === existing.from);
                if (existing && fromNode) {
                    this.connectingFrom = { node: fromNode, type: 'output', index: existing.fromIdx, detached: existing };
                    return;
                }
            }
            this.connectingFrom = ioHit;
            return;
        }

        // Click on a wire: the ✕ badge disconnects, the wire itself selects it.
        // Wires are drawn under the modules, so a module under the mouse wins.
        const node = this.hitTestNode(pos.x, pos.y);
        const connHit = node ? null : this.hitTestConnection(pos.x, pos.y);
        if (connHit) {
            if (connHit.badge) {
                this.selectedConnection = null;
                this.hoveredConnection = null;
                this.app.disconnectInput(connHit.conn.to, connHit.conn.toIdx);
            } else {
                this.selectedConnection = connHit.conn;
                this.selectNode(null);
                this.app.selectModule(null);
            }
            return;
        }
        this.selectedConnection = null;

        if (node) {
            this.draggedNode = node;
            this.nodeMoved = false;
            this.dragOffset = { x: pos.x - node.x, y: pos.y - node.y };
            this.selectNode(node.id);
            this.app.selectModule(node.id);
        } else {
            // empty space: pan; a click without moving clears the selection
            this.isPanning = true;
            this.panMoved = false;
            this.panStart = { x: e.offsetX - this.offset.x, y: e.offsetY - this.offset.y };
            this.canvas.style.cursor = 'grabbing';
        }
    }

    onMouseMove(e) {
        const pos = this.screenToWorld(e.offsetX, e.offsetY);

        // Always track mouse position for rendering temporary connections
        this.mousePos = pos;

        if (this.isPanning) {
            this.panMoved = true;
            this.offset.x = e.offsetX - this.panStart.x;
            this.offset.y = e.offsetY - this.panStart.y;
            return;
        }

        if (this.draggedNode) {
            this.draggedNode.x = Math.round(pos.x - this.dragOffset.x);
            this.draggedNode.y = Math.round(pos.y - this.dragOffset.y);
            this.nodeMoved = true;
            return;
        }
        if (!e.onCanvas && !this.connectingFrom) return;   // hovering elsewhere on the page

        // Update hover state
        this.hoveredNode = this.hitTestNode(pos.x, pos.y);
        const ioHit = this.hitTestIO(pos.x, pos.y);
        const connHit = (!ioHit && !this.hoveredNode && !this.connectingFrom)
            ? this.hitTestConnection(pos.x, pos.y) : null;
        this.hoveredConnection = connHit ? connHit.conn : null;
        this.hoveredBadge = !!(connHit && connHit.badge);
        this.canvas.title = ioHit ? this.portTooltip(ioHit)
            : connHit ? (connHit.badge ? 'Click to disconnect' : 'Click to select, then Delete to disconnect')
            : '';

        if (ioHit || this.hoveredNode || connHit) {
            this.canvas.style.cursor = 'pointer';
        } else {
            this.canvas.style.cursor = 'grab';
        }
    }

    onMouseUp(e) {
        const pos = this.screenToWorld(e.offsetX, e.offsetY);

        if (this.isPanning) {
            this.isPanning = false;
            this.canvas.style.cursor = 'grab';
            if (!this.panMoved) {
                this.selectNode(null);
                this.app.selectModule(null);
            }
        }

        if (this.draggedNode) {
            if (this.nodeMoved) {
                // Save position to backend
                this.app.updateModuleProperty(this.draggedNode.id, 'x', this.draggedNode.x);
                this.app.updateModuleProperty(this.draggedNode.id, 'y', this.draggedNode.y);
                this.pendingPos.set(this.draggedNode.id,
                    { x: this.draggedNode.x, y: this.draggedNode.y, t: Date.now() });
            }
            this.draggedNode = null;
            this.nodeMoved = false;
        }

        if (this.connectingFrom) {
            const ioHit = this.hitTestIO(pos.x, pos.y);
            const detached = this.connectingFrom.detached;
            if (detached) {
                // Picked up an existing wire from an input
                if (ioHit && ioHit.type === 'input' && this.canConnect(this.connectingFrom, ioHit)) {
                    if (ioHit.node.id !== detached.to || ioHit.index !== detached.toIdx) {
                        this.app.rerouteConnection(detached, ioHit.node.id, ioHit.index);
                    }
                } else if (!ioHit) {
                    this.app.disconnectInput(detached.to, detached.toIdx);
                }
                this.connectingFrom = null;
                return;
            }
            if (ioHit && this.canConnect(this.connectingFrom, ioHit)) {
                // Make connection
                if (this.connectingFrom.type === 'output') {
                    this.app.connectModules(
                        this.connectingFrom.node.id,
                        this.connectingFrom.index,
                        ioHit.node.id,
                        ioHit.index
                    );
                } else {
                    this.app.connectModules(
                        ioHit.node.id,
                        ioHit.index,
                        this.connectingFrom.node.id,
                        this.connectingFrom.index
                    );
                }
            }
            this.connectingFrom = null;
        }
    }

    onWheel(e) {
        e.preventDefault();
        const delta = e.deltaY > 0 ? 0.9 : 1.1;
        const newZoom = Math.max(0.1, Math.min(2.0, this.zoom * delta));

        // Zoom toward mouse position
        const mouseX = e.offsetX;
        const mouseY = e.offsetY;
        this.offset.x = mouseX - (mouseX - this.offset.x) * (newZoom / this.zoom);
        this.offset.y = mouseY - (mouseY - this.offset.y) * (newZoom / this.zoom);

        this.zoom = newZoom;
        this.app.ui.updateZoomDisplay(Math.round(this.zoom * 100));
    }

    onDoubleClick(e) {
        const pos = this.screenToWorld(e.offsetX, e.offsetY);
        const node = this.hitTestNode(pos.x, pos.y);
        if (node) {
            this.selectNode(node.id);
            this.app.selectModule(node.id);
        }
    }

    onContextMenu(e) {
        e.preventDefault();
        const pos = this.screenToWorld(e.offsetX, e.offsetY);
        const node = this.hitTestNode(pos.x, pos.y);
        if (node) {
            this.app.ui.showContextMenu(e.clientX, e.clientY, node);
        }
    }

    portTooltip(hit) {
        const port = (hit.type === 'input' ? hit.node.inputs : hit.node.outputs)[hit.index] || {};
        const info = portTypeInfo(port.type);
        const dir = hit.type === 'input' ? 'Input' : 'Output';
        let s = `${dir} ${hit.index}: ${port.name || ''}  [${info.type}]`;
        if (port.description) s += `\n${port.description}`;
        if (hit.type === 'input') {
            const c = this.connections.find(c => c.to === hit.node.id && c.toIdx === hit.index);
            s += c ? `\nConnected from ${c.from} (output ${c.fromIdx}) - drag to move/disconnect` : '\nNot connected - drag from an output to here';
        } else {
            const n = this.connections.filter(c => c.from === hit.node.id && c.fromIdx === hit.index).length;
            s += n ? `\nFeeds ${n} input${n > 1 ? 's' : ''}` : '\nNot connected - drag to an input';
        }
        return s;
    }

    cancelInteraction() {
        this.connectingFrom = null;
        this.selectedConnection = null;
    }

    sameConnection(a, b) {
        return !!a && !!b && a.from === b.from && a.fromIdx === b.fromIdx && a.to === b.to && a.toIdx === b.toIdx;
    }

    // Endpoints of a wire in world coordinates
    connectionEnds(conn) {
        const fromNode = this.nodes.find(n => n.id === conn.from);
        const toNode = this.nodes.find(n => n.id === conn.to);
        if (!fromNode || !toNode) return null;
        return { start: this.getOutputPosition(fromNode, conn.fromIdx), end: this.getInputPosition(toNode, conn.toIdx) };
    }

    // Point on the same bezier drawConnection() uses
    bezierPoint(x1, y1, x2, y2, t) {
        const midX = (x1 + x2) / 2;
        const u = 1 - t;
        return {
            x: u * u * u * x1 + 3 * u * u * t * midX + 3 * u * t * t * midX + t * t * t * x2,
            y: u * u * u * y1 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y2
        };
    }

    // Nearest wire within a few screen pixels; badge = over the ✕ at the wire's middle
    hitTestConnection(x, y) {
        const tol = 7 / this.zoom;
        const badgeR = 10 / this.zoom;
        let best = null;
        for (const conn of this.connections) {
            const ends = this.connectionEnds(conn);
            if (!ends) continue;
            const { start: s, end: e } = ends;
            const mid = this.bezierPoint(s.x, s.y, e.x, e.y, 0.5);
            if (Math.hypot(x - mid.x, y - mid.y) < badgeR) {
                return { conn, badge: true };
            }
            let prev = s;
            for (let i = 1; i <= 32; i++) {
                const p = this.bezierPoint(s.x, s.y, e.x, e.y, i / 32);
                const d = this.distToSegment(x, y, prev, p);
                if (d < tol && (!best || d < best.d)) best = { conn, badge: false, d };
                prev = p;
            }
        }
        return best;
    }

    distToSegment(px, py, a, b) {
        const dx = b.x - a.x, dy = b.y - a.y;
        const len2 = dx * dx + dy * dy;
        let t = len2 ? ((px - a.x) * dx + (py - a.y) * dy) / len2 : 0;
        t = Math.max(0, Math.min(1, t));
        return Math.hypot(px - (a.x + t * dx), py - (a.y + t * dy));
    }

    hitTestNode(x, y) {
        // Test in reverse order (topmost first)
        for (let i = this.nodes.length - 1; i >= 0; i--) {
            const node = this.nodes[i];
            if (x >= node.x && x <= node.x + node.width &&
                y >= node.y && y <= node.y + node.height) {
                return node;
            }
        }
        return null;
    }

    hitTestIO(x, y) {
        const radius = 8;
        for (const node of this.nodes) {
            // Test inputs
            for (let i = 0; i < node.inputs.length; i++) {
                const ioPos = this.getInputPosition(node, i);
                const dist = Math.hypot(x - ioPos.x, y - ioPos.y);
                if (dist < radius) {
                    return { node, type: 'input', index: i };
                }
            }
            // Test outputs
            for (let i = 0; i < node.outputs.length; i++) {
                const ioPos = this.getOutputPosition(node, i);
                const dist = Math.hypot(x - ioPos.x, y - ioPos.y);
                if (dist < radius) {
                    return { node, type: 'output', index: i };
                }
            }
        }
        return null;
    }

    canConnect(from, to) {
        // Cannot connect same type
        if (from.type === to.type) return false;
        // Cannot connect to self
        if (from.node === to.node) return false;
        return true;
    }

    getInputPosition(node, index) {
        return {
            x: node.x,
            y: node.y + 40 + index * 24 + 12
        };
    }

    getOutputPosition(node, index) {
        return {
            x: node.x + node.width,
            y: node.y + 40 + index * 24 + 12
        };
    }

    updateNodes(modules) {
        // Build a map of existing nodes to preserve their current positions

        this.nodes = [];
        this.connections = [];

        for (const [id, data] of Object.entries(modules)) {
            const module = this.app.modules.find(m => m.name === data.name);

            // Check if this node already exists and is being dragged
            const isDragging = this.draggedNode && this.draggedNode.id === id;
            // a just-dropped node keeps its spot until the server reports it (no jump back)
            let pending = this.pendingPos.get(id);
            if (pending && ((parseInt(data.properties.x) === pending.x && parseInt(data.properties.y) === pending.y)
                    || Date.now() - pending.t > 3000)) {
                this.pendingPos.delete(id);
                pending = null;
            }

            const node = {
                id,
                name: data.name,
                category: module?.category || 'utility',
                // Preserve position if dragging, otherwise use server position
                x: isDragging ? this.draggedNode.x : pending ? pending.x : (parseInt(data.properties.x) || 50),
                y: isDragging ? this.draggedNode.y : pending ? pending.y : (parseInt(data.properties.y) || 50),
                width: 236,   // replaced by nodeWidth() below
                height: 100,
                inputs: data.inputs || [],
                outputs: data.outputs || [],
                properties: data.properties,
                propertiesInfos: data.propertiesInfos
            };

            node.width = this.nodeWidth(node);

            // Calculate height based on IO count
            const ioCount = Math.max(node.inputs.length, node.outputs.length);
            node.height = Math.max(100, 40 + ioCount * 24 + 40);

            this.nodes.push(node);
            // the polled refresh replaces node objects: keep dragging the new one
            if (isDragging) this.draggedNode = node;
            if (this.hoveredNode && this.hoveredNode.id === id) this.hoveredNode = node;

            // Extract connections
            if (data.outputs) {
                data.outputs.forEach((output, outIdx) => {
                    if (Array.isArray(output.links)) {
                        // { module, input }: the real input port of each connection
                        for (const l of output.links) {
                            if (l.input < 0) continue;
                            this.connections.push({ from: id, fromIdx: outIdx, to: l.module, toIdx: l.input });
                        }
                    } else if (output.observers && typeof output.observers === 'object') {
                        // legacy servers: keys are observer numbers, not input ports (best effort)
                        // observers is an object like { "0": "ModuleId123" }
                        Object.entries(output.observers).forEach(([inIdx, targetId]) => {
                            this.connections.push({
                                from: id,
                                fromIdx: outIdx,
                                to: targetId,
                                toIdx: parseInt(inIdx)
                            });
                        });
                    }
                });
            }
        }

        // Drop selection/hover of wires that no longer exist
        if (this.selectedConnection && !this.connections.some(c => this.sameConnection(c, this.selectedConnection))) {
            this.selectedConnection = null;
        }
        if (this.hoveredConnection && !this.connections.some(c => this.sameConnection(c, this.hoveredConnection))) {
            this.hoveredConnection = null;
        }

        // Update draggedNode reference if it's still being dragged
        if (this.draggedNode) {
            const updatedNode = this.nodes.find(n => n.id === this.draggedNode.id);
            if (updatedNode) {
                this.draggedNode = updatedNode;
            }
        }
    }

    // Width that fits the title and the widest input + output labels on one row
    nodeWidth(node) {
        const ctx = this.ctx;
        const font = "-apple-system, BlinkMacSystemFont, 'Segoe UI', system-ui, sans-serif";
        const labelW = (port) => {
            const info = portTypeInfo(port.type);
            const hint = imageHint(port);
            ctx.font = `11px ${font}`;
            const nameW = ctx.measureText(port.name || '').width;
            ctx.font = `600 9px ${font}`;
            const badgeW = ctx.measureText(hint ? `${info.label} ${hint}` : info.label).width + 8;
            return nameW + 5 + badgeW;
        };
        const maxIn = Math.max(0, ...node.inputs.map(labelW));
        const maxOut = Math.max(0, ...node.outputs.map(labelW));
        ctx.font = `bold 14px ${font}`;
        const titleW = ctx.measureText(node.name).width + 32;
        // 12px from each port dot to its label, plus a gap between the two labels
        const portsW = (maxIn ? maxIn + 12 : 0) + (maxOut ? maxOut + 12 : 0) + 24;
        return Math.ceil(Math.max(150, titleW, portsW) / 4) * 4;
    }

    selectNode(nodeId) {
        this.selectedNode = nodeId;
    }

    zoomIn() {
        this.zoom = Math.min(2.0, this.zoom * 1.2);
        this.app.ui.updateZoomDisplay(Math.round(this.zoom * 100));
    }

    zoomOut() {
        this.zoom = Math.max(0.1, this.zoom / 1.2);
        this.app.ui.updateZoomDisplay(Math.round(this.zoom * 100));
    }

    // Layered (Sugiyama-style) left-to-right layout:
    //  1. split into connected components (stacked vertically)
    //  2. column = longest path from a source, so data always flows left -> right
    //  3. order rows per column with barycenter sweeps to reduce wire crossings
    //  4. place each node near the average height of its neighbours, without overlap
    //  5. fit the view to the result
    autoLayout() {
        const H_GAP = 72;       // horizontal gap between columns (room for wires)
        const V_GAP = 32;       // vertical gap between nodes in a column
        const COMP_GAP = 72;    // gap between independent sub-pipelines
        const MARGIN = 40;

        const nodes = this.nodes;
        if (!nodes.length) return;
        const byId = new Map(nodes.map(n => [n.id, n]));
        const succ = new Map(nodes.map(n => [n.id, []]));
        const pred = new Map(nodes.map(n => [n.id, []]));
        for (const c of this.connections) {
            if (!byId.has(c.from) || !byId.has(c.to) || c.from === c.to) continue;
            succ.get(c.from).push({ id: c.to, port: c.toIdx, fromPort: c.fromIdx });
            pred.get(c.to).push({ id: c.from, port: c.fromIdx, toPort: c.toIdx });
        }

        // 1. connected components, in original order
        const compOf = new Map();
        const comps = [];
        for (const n of nodes) {
            if (compOf.has(n.id)) continue;
            const comp = [];
            const stack = [n.id];
            compOf.set(n.id, comps.length);
            while (stack.length) {
                const id = stack.pop();
                comp.push(id);
                for (const e of [...succ.get(id), ...pred.get(id)]) {
                    if (!compOf.has(e.id)) { compOf.set(e.id, comps.length); stack.push(e.id); }
                }
            }
            comps.push(comp);
        }

        let yOffset = MARGIN;
        for (const comp of comps) {
            const ids = new Set(comp);

            // 2. layer = longest path from sources (bounded iterations guard against cycles)
            const layer = new Map(comp.map(id => [id, 0]));
            for (let iter = 0; iter < comp.length; iter++) {
                let changed = false;
                for (const id of comp) {
                    for (const e of succ.get(id)) {
                        if (!ids.has(e.id)) continue;
                        if (layer.get(e.id) < layer.get(id) + 1) { layer.set(e.id, layer.get(id) + 1); changed = true; }
                    }
                }
                if (!changed) break;
            }
            // pull pure sinks/sources next to their neighbour (shorter wires)
            for (const id of comp) {
                if (pred.get(id).length === 0 && succ.get(id).length) {
                    const minChild = Math.min(...succ.get(id).map(e => layer.get(e.id)));
                    layer.set(id, Math.max(0, minChild - 1));
                }
            }

            // sinks (displays, outputs) line up in the last column
            const lastLayer = Math.max(...comp.map(id => layer.get(id)));
            for (const id of comp) {
                if (succ.get(id).length === 0 && pred.get(id).length) layer.set(id, lastLayer);
            }

            const nLayers = lastLayer + 1;
            const cols = Array.from({ length: nLayers }, () => []);
            for (const id of comp) cols[layer.get(id)].push(id);

            // 3. barycenter ordering (port index breaks ties so parallel wires don't cross)
            const pos = new Map();
            const index = () => cols.forEach(col => col.forEach((id, i) => pos.set(id, i)));
            index();
            const bary = (id, edges) => {
                const ps = edges.filter(e => ids.has(e.id)).map(e => pos.get(e.id) + (e.port || 0) * 0.01);
                return ps.length ? ps.reduce((a, b) => a + b, 0) / ps.length : null;
            };
            for (let sweep = 0; sweep < 6; sweep++) {
                const down = sweep % 2 === 0;
                const order = down ? cols.keys() : [...cols.keys()].reverse();
                for (const li of order) {
                    const col = cols[li];
                    const key = new Map(col.map(id => {
                        const b = bary(id, down ? pred.get(id) : succ.get(id));
                        return [id, b === null ? pos.get(id) : b];
                    }));
                    col.sort((a, b) => key.get(a) - key.get(b));
                    col.forEach((id, i) => pos.set(id, i));
                }
            }

            // 4. coordinates: columns sized to their widest node
            const colX = [];
            let x = MARGIN;
            for (const col of cols) {
                colX.push(x);
                x += Math.max(...col.map(id => byId.get(id).width)) + H_GAP;
            }
            // y: align ports so main data paths are straight horizontal wires
            const portY = (idx) => 40 + idx * 24 + 12;   // see getInput/OutputPosition
            const median = (vals) => { const v = [...vals].sort((p, q) => p - q); return v[Math.floor((v.length - 1) / 2)]; };
            const y = new Map();
            for (let li = 0; li < nLayers; li++) {
                let cursor = 0;
                for (const id of cols[li]) {
                    const n = byId.get(id);
                    const ins = pred.get(id).filter(e => y.has(e.id));
                    let want = cursor;
                    if (ins.length) {
                        // prefer the input on the lowest port index (the main image input)
                        const minPort = Math.min(...ins.map(e => e.toPort));
                        const main = ins.filter(e => e.toPort === minPort);
                        want = median(main.map(e => y.get(e.id) + portY(e.port) - portY(e.toPort)));
                    }
                    const yy = Math.max(cursor, want);
                    y.set(id, yy);
                    cursor = yy + n.height + V_GAP;
                }
            }
            // backward pass: line up sources with the first node they feed, when there is room
            for (let li = nLayers - 2; li >= 0; li--) {
                const col = cols[li];
                for (let i = 0; i < col.length; i++) {
                    const id = col[i];
                    if (pred.get(id).length) continue;
                    const outs = succ.get(id).filter(e => y.has(e.id))
                        .sort((p, q) => y.get(p.id) - y.get(q.id));
                    if (!outs.length) continue;
                    const n = byId.get(id);
                    const first = outs[0];
                    const want = y.get(first.id) + portY(first.port) - portY(first.fromPort);
                    const lo = i > 0 ? y.get(col[i - 1]) + byId.get(col[i - 1]).height + V_GAP : -Infinity;
                    const hi = i < col.length - 1 ? y.get(col[i + 1]) - n.height - V_GAP : Infinity;
                    y.set(id, Math.min(Math.max(want, lo), hi));
                }
            }

            const minY = Math.min(...comp.map(id => y.get(id)));
            let maxBottom = 0;
            for (let li = 0; li < nLayers; li++) {
                for (const id of cols[li]) {
                    const n = byId.get(id);
                    n.x = Math.round(colX[li]);
                    n.y = Math.round(y.get(id) - minY + yOffset);
                    maxBottom = Math.max(maxBottom, n.y + n.height);
                }
            }
            yOffset = maxBottom + COMP_GAP;
        }

        // save positions in one batch
        this.app.saveNodePositions(nodes.map(n => ({ id: n.id, x: n.x, y: n.y })));
        this.fitToView();
    }

    // Zoom/pan so every node is visible
    fitToView(padding = 24) {
        if (!this.nodes.length) return;
        const minX = Math.min(...this.nodes.map(n => n.x));
        const minY = Math.min(...this.nodes.map(n => n.y));
        const maxX = Math.max(...this.nodes.map(n => n.x + n.width));
        const maxY = Math.max(...this.nodes.map(n => n.y + n.height));
        const w = this.displayWidth || this.canvas.clientWidth;
        const h = this.displayHeight || this.canvas.clientHeight;
        const fit = Math.min((w - 2 * padding) / (maxX - minX), (h - 2 * padding) / (maxY - minY));
        const zoom = Math.max(0.75, Math.min(1.0, fit));   // keep text readable; scroll beyond that
        this.zoom = zoom;
        // centre when it fits, otherwise start at the top-left (pan/minimap for the rest)
        const gw = (maxX - minX) * zoom, gh = (maxY - minY) * zoom;
        this.offset.x = (gw + 2 * padding <= w ? (w - gw) / 2 : padding) - minX * zoom;
        this.offset.y = (gh + 2 * padding <= h ? (h - gh) / 2 : padding) - minY * zoom;
        this.app.ui.updateZoomDisplay(Math.round(this.zoom * 100));
    }

    setupMinimap() {
        if (!this.minimap) return;
        let dragging = false;
        const jump = (e) => {
            const v = this.miniView;
            if (!v) return;
            const r = this.minimap.getBoundingClientRect();
            const sx = (e.clientX - r.left) * (this.minimap.width / r.width);
            const sy = (e.clientY - r.top) * (this.minimap.height / r.height);
            // world point under the cursor becomes the view centre
            const wx = (sx - v.ox) / v.scale, wy = (sy - v.oy) / v.scale;
            const w = this.displayWidth || this.canvas.clientWidth, h = this.displayHeight || this.canvas.clientHeight;
            this.offset.x = w / 2 - wx * this.zoom;
            this.offset.y = h / 2 - wy * this.zoom;
        };
        this.minimap.style.cursor = 'pointer';
        this.minimap.addEventListener('mousedown', (e) => { dragging = true; jump(e); e.preventDefault(); });
        window.addEventListener('mousemove', (e) => { if (dragging) jump(e); });
        window.addEventListener('mouseup', () => { dragging = false; });
    }

    // Overview: all nodes + wires, and a rectangle for the visible area
    renderMinimap() {
        const ctx = this.miniCtx;
        if (!ctx) return;
        const W = this.minimap.width, H = this.minimap.height;
        ctx.clearRect(0, 0, W, H);
        ctx.fillStyle = 'rgba(20, 20, 20, 0.85)';
        ctx.fillRect(0, 0, W, H);
        const vw = this.displayWidth || this.canvas.clientWidth, vh = this.displayHeight || this.canvas.clientHeight;
        // visible area in world coordinates
        const view = { x: -this.offset.x / this.zoom, y: -this.offset.y / this.zoom, w: vw / this.zoom, h: vh / this.zoom };
        let minX = view.x, minY = view.y, maxX = view.x + view.w, maxY = view.y + view.h;
        for (const n of this.nodes) {
            minX = Math.min(minX, n.x); minY = Math.min(minY, n.y);
            maxX = Math.max(maxX, n.x + n.width); maxY = Math.max(maxY, n.y + n.height);
        }
        const pad = 8;
        const scale = Math.min((W - 2 * pad) / Math.max(1, maxX - minX), (H - 2 * pad) / Math.max(1, maxY - minY));
        const ox = pad - minX * scale + ((W - 2 * pad) - (maxX - minX) * scale) / 2;
        const oy = pad - minY * scale + ((H - 2 * pad) - (maxY - minY) * scale) / 2;
        this.miniView = { scale, ox, oy };
        const X = (x) => ox + x * scale, Y = (y) => oy + y * scale;

        ctx.lineWidth = 1;
        for (const c of this.connections) {
            const ends = this.connectionEnds(c);
            if (!ends) continue;
            const fromNode = this.nodes.find(n => n.id === c.from);
            ctx.strokeStyle = portTypeInfo(fromNode?.outputs?.[c.fromIdx]?.type).color;
            ctx.globalAlpha = 0.7;
            ctx.beginPath();
            ctx.moveTo(X(ends.start.x), Y(ends.start.y));
            ctx.lineTo(X(ends.end.x), Y(ends.end.y));
            ctx.stroke();
        }
        ctx.globalAlpha = 1;
        const colors = { ml: '#9f46e4', input: '#4ec9b0', output: '#ce9178', filter: '#dcdcaa', utility: '#999999' };
        for (const n of this.nodes) {
            ctx.fillStyle = '#3a3a3d';
            ctx.fillRect(X(n.x), Y(n.y), n.width * scale, n.height * scale);
            ctx.fillStyle = colors[n.category] || colors.utility;
            ctx.fillRect(X(n.x), Y(n.y), n.width * scale, Math.max(2, 40 * scale));
            if (n.id === this.selectedNode) {
                ctx.strokeStyle = '#0078d4';
                ctx.lineWidth = 2;
                ctx.strokeRect(X(n.x), Y(n.y), n.width * scale, n.height * scale);
                ctx.lineWidth = 1;
            }
        }
        ctx.strokeStyle = 'rgba(255, 255, 255, 0.8)';
        ctx.fillStyle = 'rgba(255, 255, 255, 0.06)';
        ctx.fillRect(X(view.x), Y(view.y), view.w * scale, view.h * scale);
        ctx.strokeRect(X(view.x) + 0.5, Y(view.y) + 0.5, view.w * scale - 1, view.h * scale - 1);
    }

    startRenderLoop() {
        const render = () => {
            this.render();
            this.renderMinimap();
            requestAnimationFrame(render);
        };
        requestAnimationFrame(render);
    }

    render() {
        const ctx = this.ctx;
        const dpr = this.dpr || 1;

        // Clear canvas (full canvas size including DPR)
        ctx.clearRect(0, 0, this.canvas.width, this.canvas.height);

        // Apply DPR scaling first
        ctx.save();
        ctx.scale(dpr, dpr);

        // Apply transform (zoom and pan in display space)
        ctx.translate(this.offset.x, this.offset.y);
        ctx.scale(this.zoom, this.zoom);

        // Draw connections
        this.renderConnections();

        // Draw connection being created
        if (this.connectingFrom) {
            this.renderTemporaryConnection();
        }

        // Draw nodes
        for (const node of this.nodes) {
            this.renderNode(node);
        }

        ctx.restore();
    }

    renderConnections() {
        const ctx = this.ctx;

        const detached = this.connectingFrom?.detached;
        for (const conn of this.connections) {
            // wire currently picked up is drawn as the temporary connection instead
            if (this.sameConnection(conn, detached)) continue;
            const ends = this.connectionEnds(conn);
            if (!ends) continue;
            const { start, end } = ends;

            const selected = this.sameConnection(conn, this.selectedConnection);
            const hovered = this.sameConnection(conn, this.hoveredConnection);
            const fromNode = this.nodes.find(n => n.id === conn.from);
            const typeColor = portTypeInfo(fromNode?.outputs?.[conn.fromIdx]?.type).color;
            const color = selected ? '#ff8c42' : hovered ? '#ffffff' : typeColor;
            this.drawConnection(start.x, start.y, end.x, end.y, color, false, selected || hovered ? 3.5 : 2);

            if (selected || hovered) {
                this.drawDisconnectBadge(this.bezierPoint(start.x, start.y, end.x, end.y, 0.5),
                    hovered && this.hoveredBadge);
            }
        }
    }

    // Round ✕ button at the middle of a hovered/selected wire
    drawDisconnectBadge(p, active) {
        const ctx = this.ctx;
        const r = 9 / this.zoom;
        ctx.save();
        ctx.setLineDash([]);
        ctx.fillStyle = active ? '#e5484d' : '#3c3c3c';
        ctx.strokeStyle = '#ffffff';
        ctx.lineWidth = 1.5 / this.zoom;
        ctx.beginPath();
        ctx.arc(p.x, p.y, r, 0, Math.PI * 2);
        ctx.fill();
        ctx.stroke();
        const k = r * 0.45;
        ctx.lineWidth = 2 / this.zoom;
        ctx.beginPath();
        ctx.moveTo(p.x - k, p.y - k);
        ctx.lineTo(p.x + k, p.y + k);
        ctx.moveTo(p.x + k, p.y - k);
        ctx.lineTo(p.x - k, p.y + k);
        ctx.stroke();
        ctx.restore();
    }

    renderTemporaryConnection() {
        const from = this.connectingFrom;
        const fromNode = from.node;
        const start = from.type === 'output'
            ? this.getOutputPosition(fromNode, from.index)
            : this.getInputPosition(fromNode, from.index);

        // Use the stored mouse position
        this.drawConnection(start.x, start.y, this.mousePos.x, this.mousePos.y, '#888888', true);
    }

    drawConnection(x1, y1, x2, y2, color, dashed = false, width = 2) {
        const ctx = this.ctx;
        const midX = (x1 + x2) / 2;

        ctx.strokeStyle = color;
        ctx.lineWidth = width;
        if (dashed) {
            ctx.setLineDash([5, 5]);
        } else {
            ctx.setLineDash([]);
        }

        ctx.beginPath();
        ctx.moveTo(x1, y1);
        ctx.bezierCurveTo(midX, y1, midX, y2, x2, y2);
        ctx.stroke();
    }

    renderNode(node) {
        const ctx = this.ctx;
        const isSelected = node.id === this.selectedNode;
        const isHovered = node === this.hoveredNode;

        // Get category color
        const colors = {
            ml: '#9f46e4',
            input: '#4ec9b0',
            output: '#ce9178',
            filter: '#dcdcaa',
            utility: '#999999'
        };
        const headerColor = colors[node.category] || colors.utility;

        // Shadow
        if (isHovered || isSelected) {
            ctx.shadowColor = 'rgba(0, 0, 0, 0.5)';
            ctx.shadowBlur = 20;
            ctx.shadowOffsetY = 5;
        }

        // Bypassed: drawn faded, with a tag and a dashed pass-through line
        const bypassed = isBypassed(node);
        ctx.save();
        if (bypassed) ctx.globalAlpha = 0.45;

        // Node body
        ctx.fillStyle = '#2d2d30';
        const nodeError = this.app.isRunning ? this.app.stats?.[node.id]?.error : null;
        ctx.strokeStyle = isSelected ? '#0078d4' : nodeError ? '#e5484d' : '#454545';
        ctx.lineWidth = isSelected || nodeError ? 3 : 1;
        this.roundRect(ctx, node.x, node.y, node.width, node.height, 8, true, true);

        ctx.shadowColor = 'transparent';
        ctx.shadowBlur = 0;
        ctx.shadowOffsetY = 0;

        // Header
        ctx.fillStyle = headerColor;
        this.roundRect(ctx, node.x, node.y, node.width, 40, 8, true, false);
        ctx.fillRect(node.x, node.y + 32, node.width, 8);

        // Title
        ctx.fillStyle = '#ffffff';
        ctx.font = 'bold 14px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        ctx.fillText(node.name, node.x + node.width / 2, node.y + 20);

        // Performance strip (while running): fps + ms per frame and a load bar;
        // modules with a live status (recording, video position) show it instead,
        // with a progress bar when the job is finite
        const st = this.app.isRunning ? this.app.stats?.[node.id] : null;
        const hasProgress = st && typeof st.progress === 'number';
        if (st && st.error) {
            // an error beats the performance strip: the module is not doing its job
            ctx.save();
            ctx.font = "600 10px -apple-system, BlinkMacSystemFont, 'Segoe UI', system-ui, sans-serif";
            ctx.textAlign = 'right';
            ctx.fillStyle = '#f48771';
            let text = '⚠ ' + st.error;
            const maxW = node.width - 16;
            if (ctx.measureText(text).width > maxW) {
                while (text.length > 1 && ctx.measureText(text + '…').width > maxW) text = text.slice(0, -1);
                text += '…';
            }
            ctx.fillText(text, node.x + node.width - 8, node.y + node.height - 24);
            ctx.restore();
        } else if (st && (st.total_process_frame > 0 || st.status)) {
            const msv = (st.average_process_time || 0) * 1000;
            const budget = st.average_fps > 0 ? 1000 / st.average_fps : 33.3;
            const share = hasProgress ? Math.min(1, st.progress) : Math.min(1, msv / budget);
            const col = hasProgress ? '#4fc1ff'
                : share > 0.6 ? '#f48771' : share > 0.3 ? '#d7ba7d' : '#4ec9b0';
            const by = node.y + node.height - 34;   // text at -24, bar at -18, id line at -10
            ctx.save();
            ctx.fillStyle = '#1e1e1e';
            ctx.fillRect(node.x + 8, by + 16, node.width - 16, 3);
            ctx.fillStyle = col;
            ctx.fillRect(node.x + 8, by + 16, Math.max(2, (node.width - 16) * share), 3);
            ctx.font = "600 10px -apple-system, BlinkMacSystemFont, 'Segoe UI', system-ui, sans-serif";
            ctx.textAlign = 'right';
            ctx.fillStyle = col;
            // live status (video position, recording) plus the time per frame
            const perf = st.total_process_frame > 0 ? `${msv.toFixed(1)} ms` : '';
            let text = st.status ? (perf ? `${st.status} · ${perf}` : st.status)
                : `${st.average_fps.toFixed(0)} fps · ${msv.toFixed(1)} ms`;
            const maxW = node.width - 16;
            if (ctx.measureText(text).width > maxW) {
                while (text.length > 1 && ctx.measureText(text + '…').width > maxW) text = text.slice(0, -1);
                text += '…';
            }
            ctx.fillText(text, node.x + node.width - 8, by + 10);
            ctx.restore();
        }

        // ID (smaller)
        ctx.fillStyle = '#cccccc';
        ctx.font = '10px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';
        ctx.fillText(node.id, node.x + node.width / 2, node.y + node.height - 10);

        // Draw IO ports
        ctx.textAlign = 'left';
        ctx.font = '11px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';

        // Inputs
        node.inputs.forEach((input, i) => {
            const pos = this.getInputPosition(node, i);

            this.drawPort(ctx, node, input, i, 'input', pos);

            // Label
            this.drawPortLabel(ctx, input, pos.x + 12, pos.y + 4, 'left');
        });

        // Outputs
        ctx.textAlign = 'right';
        node.outputs.forEach((output, i) => {
            const pos = this.getOutputPosition(node, i);

            this.drawPort(ctx, node, output, i, 'output', pos);

            // Label
            this.drawPortLabel(ctx, output, pos.x - 12, pos.y + 4, 'right');
        });
        ctx.restore();   // end of the faded (bypassed) drawing

        if (bypassed) {
            // dashed line from each image input to the output it is passed to (same rule as the server)
            ctx.save();
            ctx.strokeStyle = '#d7ba7d';
            ctx.lineWidth = 2;
            ctx.setLineDash([6, 4]);
            node.inputs.forEach((input, i) => {
                if (input.type !== 'cv::Mat') return;
                let o = node.outputs[i]?.type === input.type ? i : node.outputs.findIndex(out => out.type === input.type);
                if (o < 0) return;
                const a = this.getInputPosition(node, i), b = this.getOutputPosition(node, o);
                ctx.beginPath();
                ctx.moveTo(a.x, a.y);
                ctx.bezierCurveTo((a.x + b.x) / 2, a.y, (a.x + b.x) / 2, b.y, b.x, b.y);
                ctx.stroke();
            });
            ctx.setLineDash([]);
            // tag in the header
            ctx.font = "700 9px -apple-system, BlinkMacSystemFont, 'Segoe UI', system-ui, sans-serif";
            const tag = 'BYPASS', tw = ctx.measureText(tag).width + 10;
            ctx.fillStyle = '#d7ba7d';
            this.roundRect(ctx, node.x + node.width - tw - 6, node.y + 6, tw, 14, 3, true, false);
            ctx.fillStyle = '#1e1e1e';
            ctx.textAlign = 'center';
            ctx.textBaseline = 'middle';
            ctx.fillText(tag, node.x + node.width - tw / 2 - 6, node.y + 13.5);
            ctx.restore();
        }
    }

    // Port dot: filled with the type color when connected, ring when free
    drawPort(ctx, node, port, index, dir, pos) {
        const info = portTypeInfo(port.type);
        const connected = dir === 'input'
            ? this.connections.some(c => c.to === node.id && c.toIdx === index)
            : this.connections.some(c => c.from === node.id && c.fromIdx === index);
        const hot = this.connectingFrom && this.connectingFrom.node !== node &&
            this.connectingFrom.type !== dir;   // valid drop target while dragging a wire

        ctx.save();
        if (hot) {
            ctx.fillStyle = info.color + '40';
            ctx.beginPath();
            ctx.arc(pos.x, pos.y, 11, 0, Math.PI * 2);
            ctx.fill();
        }
        ctx.beginPath();
        ctx.arc(pos.x, pos.y, 6, 0, Math.PI * 2);
        ctx.fillStyle = connected ? info.color : '#1e1e1e';
        ctx.fill();
        ctx.strokeStyle = info.color;
        ctx.lineWidth = 2.5;
        ctx.stroke();
        ctx.restore();
    }

    // "name [type]" - name plus a small colored type badge; inputs left, outputs right
    drawPortLabel(ctx, port, x, y, align) {
        const info = portTypeInfo(port.type);
        const name = port.name || '';
        const hint = imageHint(port);
        const badge = hint ? `${info.label} ${hint}` : info.label;

        ctx.save();
        ctx.textAlign = 'left';
        ctx.textBaseline = 'alphabetic';
        ctx.font = '11px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';
        const nameW = ctx.measureText(name).width;
        ctx.font = '600 9px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';
        const badgeW = ctx.measureText(badge).width + 8;
        const gap = 5;
        const total = nameW + gap + badgeW;
        const startX = align === 'right' ? x - total : x;

        ctx.font = '11px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';
        ctx.fillStyle = '#d4d4d4';
        ctx.fillText(name, startX, y);

        const bx = startX + nameW + gap, by = y - 10, bh = 13;
        ctx.fillStyle = info.color + '33';
        ctx.strokeStyle = info.color + 'aa';
        ctx.lineWidth = 1;
        this.roundRect(ctx, bx, by, badgeW, bh, 4, true, true);
        ctx.font = '600 9px -apple-system, BlinkMacSystemFont, \'Segoe UI\', system-ui, sans-serif';
        ctx.fillStyle = info.color;
        ctx.fillText(badge, bx + 4, y);
        ctx.restore();
    }

    roundRect(ctx, x, y, width, height, radius, fill, stroke) {
        ctx.beginPath();
        ctx.moveTo(x + radius, y);
        ctx.lineTo(x + width - radius, y);
        ctx.quadraticCurveTo(x + width, y, x + width, y + radius);
        ctx.lineTo(x + width, y + height - radius);
        ctx.quadraticCurveTo(x + width, y + height, x + width - radius, y + height);
        ctx.lineTo(x + radius, y + height);
        ctx.quadraticCurveTo(x, y + height, x, y + height - radius);
        ctx.lineTo(x, y + radius);
        ctx.quadraticCurveTo(x, y, x + radius, y);
        ctx.closePath();
        if (fill) ctx.fill();
        if (stroke) ctx.stroke();
    }
}
