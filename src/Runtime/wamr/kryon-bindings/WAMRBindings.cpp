#include "WAMRBindings.h"
#include "../../JSBindings.h"
#include "../../AppResources.h"
#include "../../../Kernel/Services/NotificationManager.h"

void wamr_display_cleanup();
void wamr_system_cleanup();

TFT_eSPI* WAMRBindings::s_tft = nullptr;
String WAMRBindings::s_sandboxRoot = "";
String WAMRBindings::s_activeFilePath = "";
static bool s_allRegistered = false;

void WAMRBindings::setActiveFilePath(const char* path) {
    s_activeFilePath = path ? String(path) : "";
    refreshCallerHomeRole();
}

String WAMRBindings::getActiveFilePath() {
    return s_activeFilePath;
}

void WAMRBindings::setSandboxRoot(const String& root) {
    s_sandboxRoot = root;
    if (s_sandboxRoot.length() > 0 && !s_sandboxRoot.endsWith("/")) {
        s_sandboxRoot += "/";
    }
    JSBindings::setSandboxRoot(root);
    refreshCallerHomeRole();
}

String WAMRBindings::getSandboxRoot() {
    return s_sandboxRoot;
}

bool WAMRBindings::checkSandboxPath(const char* rawPath, String& outResolved) {
    return JSBindings::checkStoragePath(rawPath, outResolved);
}

void WAMRBindings::registerAll(TFT_eSPI* tft) {
    s_tft = tft;
    JSBindings::setTFT(tft);
    NotificationManager::begin(tft);
    if (s_allRegistered) return;
    registerHardwareSymbols();
    registerDisplaySymbols();
    registerSystemSymbols();
    registerEngineSymbols();
    registerHomeSymbols();
    s_allRegistered = true;
}

void WAMRBindings::cleanup() {
    AppResources::release();
    wamr_display_cleanup();
    wamr_system_cleanup();
}
