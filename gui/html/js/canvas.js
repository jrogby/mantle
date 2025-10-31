// Canvas Module - Handles node rendering and interactions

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

        this.offset = { x: 0, y: 0 };
        this.zoom = 1.0;
        this.mode = 'select'; // 'select' or 'pan'
        this.isPanning = false;
        this.panStart = { x: 0, y: 0 };

        this.resizeCanvas();
        this.setupEventListeners();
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

        console.log('[Canvas] Resized to', rect.width.toFixed(0), 'x', rect.height.toFixed(0), 'display pixels,', this.canvas.width, 'x', this.canvas.height, 'canvas pixels, DPR:', dpr);
    }

    setupEventListeners() {
        // Mouse events
        this.canvas.addEventListener('mousedown', (e) => this.onMouseDown(e));
        this.canvas.addEventListener('mousemove', (e) => this.onMouseMove(e));
        this.canvas.addEventListener('mouseup', (e) => this.onMouseUp(e));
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

        // Handle window resize
        window.addEventListener('resize', () => {
            this.resizeCanvas();
        });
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
        const pos = this.screenToWorld(e.offsetX, e.offsetY);

        if (this.mode === 'pan') {
            this.isPanning = true;
            this.panStart = { x: e.offsetX - this.offset.x, y: e.offsetY - this.offset.y };
            this.canvas.style.cursor = 'grabbing';
            return;
        }

        // Check if clicking on an IO port (for connections)
        const ioHit = this.hitTestIO(pos.x, pos.y);
        if (ioHit) {
            this.connectingFrom = ioHit;
            return;
        }

        // Check if clicking on a node
        const node = this.hitTestNode(pos.x, pos.y);
        if (node) {
            this.draggedNode = node;
            this.dragOffset = { x: pos.x - node.x, y: pos.y - node.y };
            this.selectNode(node.id);
            this.app.selectModule(node.id);
        } else {
            this.selectNode(null);
            this.app.selectModule(null);
        }
    }

    onMouseMove(e) {
        const pos = this.screenToWorld(e.offsetX, e.offsetY);

        // Always track mouse position for rendering temporary connections
        this.mousePos = pos;

        if (this.isPanning) {
            this.offset.x = e.offsetX - this.panStart.x;
            this.offset.y = e.offsetY - this.panStart.y;
            return;
        }

        if (this.draggedNode) {
            this.draggedNode.x = Math.round(pos.x - this.dragOffset.x);
            this.draggedNode.y = Math.round(pos.y - this.dragOffset.y);
            return;
        }

        // Update hover state
        this.hoveredNode = this.hitTestNode(pos.x, pos.y);
        const ioHit = this.hitTestIO(pos.x, pos.y);

        if (ioHit || this.hoveredNode) {
            this.canvas.style.cursor = 'pointer';
        } else if (this.mode === 'pan') {
            this.canvas.style.cursor = 'grab';
        } else {
            this.canvas.style.cursor = 'crosshair';
        }
    }

    onMouseUp(e) {
        const pos = this.screenToWorld(e.offsetX, e.offsetY);

        if (this.isPanning) {
            this.isPanning = false;
            this.canvas.style.cursor = 'grab';
        }

        if (this.draggedNode) {
            // Save position to backend
            this.app.updateModuleProperty(this.draggedNode.id, 'x', this.draggedNode.x);
            this.app.updateModuleProperty(this.draggedNode.id, 'y', this.draggedNode.y);
            this.draggedNode = null;
        }

        if (this.connectingFrom) {
            const ioHit = this.hitTestIO(pos.x, pos.y);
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
        const existingNodes = new Map();
        for (const node of this.nodes) {
            existingNodes.set(node.id, node);
        }

        this.nodes = [];
        this.connections = [];

        for (const [id, data] of Object.entries(modules)) {
            const module = this.app.modules.find(m => m.name === data.name);

            // Check if this node already exists and is being dragged
            const existingNode = existingNodes.get(id);
            const isDragging = this.draggedNode && this.draggedNode.id === id;

            const node = {
                id,
                name: data.name,
                category: module?.category || 'utility',
                // Preserve position if dragging, otherwise use server position
                x: isDragging ? existingNode.x : (parseInt(data.properties.x) || 50),
                y: isDragging ? existingNode.y : (parseInt(data.properties.y) || 50),
                width: 200,
                height: 100,
                inputs: data.inputs || [],
                outputs: data.outputs || [],
                properties: data.properties,
                propertiesInfos: data.propertiesInfos
            };

            // Calculate height based on IO count
            const ioCount = Math.max(node.inputs.length, node.outputs.length);
            node.height = Math.max(100, 40 + ioCount * 24 + 20);

            this.nodes.push(node);

            // Extract connections
            if (data.outputs) {
                data.outputs.forEach((output, outIdx) => {
                    if (output.observers && typeof output.observers === 'object') {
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

        // Update draggedNode reference if it's still being dragged
        if (this.draggedNode) {
            const updatedNode = this.nodes.find(n => n.id === this.draggedNode.id);
            if (updatedNode) {
                this.draggedNode = updatedNode;
            }
        }
    }

    selectNode(nodeId) {
        this.selectedNode = nodeId;
    }

    setMode(mode) {
        this.mode = mode;
        if (mode === 'pan') {
            this.canvas.style.cursor = 'grab';
        } else {
            this.canvas.style.cursor = 'crosshair';
        }
    }

    zoomIn() {
        this.zoom = Math.min(2.0, this.zoom * 1.2);
        this.app.ui.updateZoomDisplay(Math.round(this.zoom * 100));
    }

    zoomOut() {
        this.zoom = Math.max(0.1, this.zoom / 1.2);
        this.app.ui.updateZoomDisplay(Math.round(this.zoom * 100));
    }

    resetZoom() {
        this.zoom = 1.0;
        this.offset = { x: 0, y: 0 };
        this.app.ui.updateZoomDisplay(100);
    }

    autoLayout() {
        const margin = 50;
        const spacing = 250;
        let x = margin;
        let y = margin;
        let maxHeight = 0;

        this.nodes.forEach((node, i) => {
            node.x = x;
            node.y = y;

            // Save position
            this.app.updateModuleProperty(node.id, 'x', node.x);
            this.app.updateModuleProperty(node.id, 'y', node.y);

            maxHeight = Math.max(maxHeight, node.height);
            x += spacing;

            if (x > this.canvas.width - margin - 200) {
                x = margin;
                y += maxHeight + 50;
                maxHeight = 0;
            }
        });
    }

    startRenderLoop() {
        const render = () => {
            this.render();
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

        for (const conn of this.connections) {
            const fromNode = this.nodes.find(n => n.id === conn.from);
            const toNode = this.nodes.find(n => n.id === conn.to);

            if (!fromNode || !toNode) continue;

            const start = this.getOutputPosition(fromNode, conn.fromIdx);
            const end = this.getInputPosition(toNode, conn.toIdx);

            this.drawConnection(start.x, start.y, end.x, end.y, '#00a0ff');
        }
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

    drawConnection(x1, y1, x2, y2, color, dashed = false) {
        const ctx = this.ctx;
        const midX = (x1 + x2) / 2;

        ctx.strokeStyle = color;
        ctx.lineWidth = 2;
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

        // Node body
        ctx.fillStyle = '#2d2d30';
        ctx.strokeStyle = isSelected ? '#0078d4' : '#454545';
        ctx.lineWidth = isSelected ? 3 : 1;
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
        ctx.font = 'bold 14px "Segoe UI"';
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        ctx.fillText(node.name, node.x + node.width / 2, node.y + 20);

        // ID (smaller)
        ctx.fillStyle = '#cccccc';
        ctx.font = '10px "Segoe UI"';
        ctx.fillText(node.id, node.x + node.width / 2, node.y + node.height - 10);

        // Draw IO ports
        ctx.textAlign = 'left';
        ctx.font = '11px "Segoe UI"';

        // Inputs
        node.inputs.forEach((input, i) => {
            const pos = this.getInputPosition(node, i);

            // Port circle
            ctx.fillStyle = '#4ec9b0';
            ctx.beginPath();
            ctx.arc(pos.x, pos.y, 6, 0, Math.PI * 2);
            ctx.fill();
            ctx.strokeStyle = '#ffffff';
            ctx.lineWidth = 2;
            ctx.stroke();

            // Label
            ctx.fillStyle = '#cccccc';
            ctx.fillText(input.name, pos.x + 12, pos.y + 4);
        });

        // Outputs
        ctx.textAlign = 'right';
        node.outputs.forEach((output, i) => {
            const pos = this.getOutputPosition(node, i);

            // Port circle
            ctx.fillStyle = '#ce9178';
            ctx.beginPath();
            ctx.arc(pos.x, pos.y, 6, 0, Math.PI * 2);
            ctx.fill();
            ctx.strokeStyle = '#ffffff';
            ctx.lineWidth = 2;
            ctx.stroke();

            // Label
            ctx.fillStyle = '#cccccc';
            ctx.fillText(output.name, pos.x - 12, pos.y + 4);
        });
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
