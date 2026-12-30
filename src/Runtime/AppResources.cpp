#include "AppResources.h"
#include "JSBindings.h"
#include "../Emulator/KryonEmuEngine.h"
#include "../Hal/Bluetooth/BluetoothEngine.h"
#include "../Hal/Boards/Board.h"
#include "../Hal/GPS/GPSEngine.h"
#include "../Hal/Graphics/FramePusher.h"
#include "../Hal/Graphics/ImageRenderer.h"
#include "../Hal/Graphics/Kryon3DEngine.h"
#include "../Hal/I2C/I2CEngine.h"
#include "../Hal/Microphone/Microphone.h"
#include "../Hal/PWM/PWMEngine.h"
#include "../Kernel/Services/NotificationManager.h"
#if !defined(KRYONOS_DISABLE_LOCAL_AI)
#include "../LocalAI/AIEngine.h"
#endif

void AppResources::release() {
    // First whatever draws on its own, then the last frame
    KryonEmu::KryonEmuEngine::release();
#if !defined(KRYONOS_DISABLE_LOCAL_AI)
    LocalAI::AIEngine::release();
#endif
    FramePusher::end();
    NotificationManager::end();
    Kryon3D::Kryon3DEngine::getInstance().releaseTarget(); // the runtimes delete the sprites next
    ImageRenderer::setTargetSprite(nullptr);

    Microphone::stopStream();
    Microphone::stop();
    if (hasRGBLED()) setRGBLED(0, 0, 0);
    PWMEngine::reset();
    I2CEngine::reset();

    if (BluetoothEngine::isEnabled()) {
        BluetoothEngine::stopKeyboard();
        BluetoothEngine::stopScan();
        BluetoothEngine::stopAdvertising();
        BluetoothEngine::stopServer();
        BluetoothEngine::disable();
    }

    const String package = JSBindings::getAppPackageName();
    if (package.length() > 0) GPSEngine::releaseAllHolds(package);
}
