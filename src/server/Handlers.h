#pragma once

#include "Request.h"

// The HTTP API. Server.cpp maps the paths to these handlers.

namespace mantle {

// FactoryApi.cpp: module types
void factoryList(Request &r);
void factoryDescribe(Request &r);
// name, description, author, gui, inputs and outputs of a module, added to mod
void describeModule(cJSON *mod, Module *module);
// current value of each property, added to mod as "properties"
void describeProperties(cJSON *mod, Module *module);

// PipelineApi.cpp: the running pipeline
void pipelineCreate(Request &r);
void pipelineRemove(Request &r);
void pipelineConnect(Request &r);
void pipelineGet(Request &r);
void pipelineSet(Request &r);
void pipelineReset(Request &r);
void pipelineGui(Request &r);
void pipelineStatus(Request &r);
void pipelineStats(Request &r);
void pipelineStart(Request &r);
void pipelineStop(Request &r);
void pipelinePause(Request &r);
void pipelineTransport(Request &r);
void pipelineDump(Request &r);

// Presets.cpp: save slots and named presets
void slotRefresh(Request &r);
void slotLoad(Request &r);
void slotSave(Request &r);
void presetList(Request &r);
void presetLoad(Request &r);

// Files.cpp: file picking for the GUI
void filesList(Request &r);
void filesLocate(Request &r);
void filesUpload(Request &r);

// PreviewStream.cpp: MJPEG preview of a module. previewStream runs on the main
// thread, the streams then on the server thread; previewMaintain (main thread,
// server thread waiting) frees ended streams and ends those whose source is gone.
void previewStream(Request &r);
void previewMaintain(Pipeline &pipeline);
int previewCount();
void previewShutdown(Pipeline &pipeline);  // server thread stopped

}  // namespace mantle
